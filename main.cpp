#include <chrono>
#include <format>
#include <fstream>
#include <span>
#include <string_view>
#include <thread>
#include <vector>

#include <ktl/api.hpp>
#include <ktl/meta.hpp>

#include <kochou/entity/queue.hpp>
#include <kochou/entity/swapchain.hpp>
#include <kochou/kochou.hpp>

#include <example_dynamic_pipeline/example_dynamic_pipeline.hpp>
#include <example_dynamic_rendering/example_dynamic_rendering.hpp>
#include <metal_window/metal_window.hpp>

namespace
{
std::vector< ktl::u32 >
read_spirv(std::string_view _filename)
{
    std::ifstream file(_filename, std::ios::ate | std::ios::binary);
    if (!file.is_open())
    {
        kochou::log::fatal("failed to open file: {}", _filename);
        return {};
    }

    auto filesize = file.tellg();
    if (filesize == std::streampos(-1))
    {
        kochou::log::fatal("failed to get file size: {}", _filename);
        return {};
    }

    if (filesize % 4 != 0)
    {
        kochou::log::fatal("SPIR-V file size not aligned to 4 bytes: {}", _filename);
        return {};
    }

    std::vector< ktl::u32 > buffer(static_cast< size_t >(filesize) / 4);
    file.seekg(0);
    file.read(reinterpret_cast< char * >(buffer.data()), filesize);

    if (file.gcount() != filesize)
    {
        kochou::log::fatal("failed to read entire SPIR-V file: {}", _filename);
        return {};
    }

    return buffer;
}

kochou::entity::shared_shader_module
make_shader_module(kochou::shared_context ctx, std::string_view spv_path)
{
    auto code = read_spirv(spv_path);
    if (code.empty())
    {
        kochou::log::fatal("shader file is empty: {}", spv_path);
        return nullptr;
    }

    auto shader_rc = kochou::entity::shader_module::make(ctx, code);
    if (!shader_rc.has_value())
    {
        kochou::log::fatal("failed to create shader module from {}: error={}", spv_path, shader_rc.error());
        return nullptr;
    }

    return shader_rc.take_value();
}
} // namespace

int
main()
{
    auto ctx_result = kochou::context::make();
    if (!ctx_result.has_value())
    {
        kochou::log::error("failed to make kochou::context");
    }
    auto ctx = ctx_result.take_value();
    {
        kochou::configure config(ctx);

        kochou::ensure< kochou::registry::metal_window >(ctx);
        kochou::ensure< kochou::registry::example_dynamic_pipeline >(ctx);
        kochou::ensure< kochou::registry::example_dynamic_rendering >(ctx);
    }
    if (ctx->status() != ktl::errc::success)
    {
        kochou::log::fatal("context is invalid, rc={}", ctx->status());
        return 0;
    }

    if (!kochou::allowed< kochou::registry::metal_window >(ctx) ||
        !kochou::allowed< kochou::registry::example_dynamic_pipeline >(ctx) ||
        !kochou::allowed< kochou::registry::example_dynamic_rendering >(ctx))
    {
        kochou::log::fatal("components not allowed, cannot continue");
        return 0;
    }

    kochou::registry::window_input_params window_params = {.title         = "kochou",
                                                           .offset_x      = 200,
                                                           .offset_y      = 200,
                                                           .width         = 400,
                                                           .height        = 400,
                                                           .is_resizable  = false,
                                                           .is_visible    = true,
                                                           .is_fullscreen = false};

    auto window_rc = kochou::registry::metal_window::make(ctx, window_params);
    if (!window_rc.has_value())
    {
        kochou::log::error("window create failed, rc={}", window_rc.error());
        return 0;
    }
    auto [window, surface] = window_rc.take_value();

    // memory
    constexpr std::array< kochou::registry::example_dynamic_pipeline::vertex, 3 > triangle = {
        {{{0.0f, -0.5f, 0.0f}, {1.0f, 0.0f, 0.0f}},
         {{0.5f, 0.5f, 0.0f}, {0.0f, 1.0f, 0.0f}},
         {{-0.5f, 0.5f, 0.0f}, {0.0f, 0.0f, 1.0f}}}};

    auto vertex_bit =
        static_cast< ktl::api::buffer_usage_flags >(ktl::api::buffer_usage_flag_bits::v_vertex_buffer_bit);
    auto buffer_requirements_rc = kochou::entity::buffer::memory_requirements(ctx, sizeof(triangle), vertex_bit,
                                                                              ktl::api::sharing_mode::v_exclusive);
    if (!buffer_requirements_rc.has_value())
    {
        kochou::log::error("buffer::memory_requirements failed, rc={}", buffer_requirements_rc.error());
        return 0;
    }
    auto buffer_requirements = buffer_requirements_rc.take_value();

    auto host_visible     = static_cast< ktl::api::flag32 >(ktl::api::memory_property_flag_bits::v_host_visible_bit);
    auto host_coherent    = static_cast< ktl::api::flag32 >(ktl::api::memory_property_flag_bits::v_host_coherent_bit);
    auto device_memory_rc = kochou::entity::device_memory::make(ctx, buffer_requirements, host_visible | host_coherent);
    if (!device_memory_rc.has_value())
    {
        kochou::log::error("device_memory::make failed, rc={}", device_memory_rc.error());
    }
    auto device_memory = device_memory_rc.take_value();

    auto buffer_rc = kochou::entity::buffer::make(ctx, device_memory, sizeof(triangle), vertex_bit,
                                                  ktl::api::sharing_mode::v_exclusive);
    if (!buffer_rc.has_value())
    {
        kochou::log::error("buffer::make failed, rc={}", buffer_rc.error());
        return 0;
    }
    auto buffer = buffer_rc.take_value();

    void * mapped = nullptr;
    auto map_rc = ktl::api::map_memory(kochou::view::device(ctx), device_memory->raw, 0, sizeof(triangle), 0, &mapped);
    if (map_rc != ktl::api::result::v_success || !mapped)
    {
        kochou::log::error("map_memory failed, rc={}", static_cast< int >(map_rc));
        return 0;
    }
    std::memcpy(mapped, triangle.data(), sizeof(triangle));
    ktl::api::unmap_memory(kochou::view::device(ctx), device_memory->raw);

    // shaders
    auto vertex_shader = make_shader_module(ctx, "/Users/urlagushka/Documents/kochou-framework/shaders/vertex.spv");
    ktl::api::pipeline_shader_stage_create_info vertex_stage;
    vertex_stage.stage  = ktl::api::shader_stage_flag_bits::v_vertex_bit;
    vertex_stage.module = vertex_shader->raw;
    vertex_stage.p_name = "main";

    auto fragment_shader = make_shader_module(ctx, "/Users/urlagushka/Documents/kochou-framework/shaders/fragment.spv");
    ktl::api::pipeline_shader_stage_create_info fragment_stage;
    fragment_stage.stage  = ktl::api::shader_stage_flag_bits::v_ragment_bit;
    fragment_stage.module = fragment_shader->raw;
    fragment_stage.p_name = "main";

    // pipeline
    std::span< kochou::entity::shared_descriptor_layout > empty_layouts;
    auto pipeline_layout_rc = kochou::entity::pipeline_layout::make(ctx, empty_layouts);
    if (!pipeline_layout_rc.has_value())
    {
        kochou::log::fatal("pipeline_layout::make failed: {}", pipeline_layout_rc.error());
        return 0;
    }
    auto pipeline_layout = pipeline_layout_rc.take_value();

    ktl::api::vertex_input_binding_description binding = {
        .binding    = 0,
        .stride     = sizeof(kochou::registry::example_dynamic_pipeline::vertex),
        .input_rate = ktl::api::vertex_input_rate::v_vertex};

    ktl::api::vertex_input_attribute_description attributes[2] = {
        {.location = 0,
         .binding  = 0,
         .format   = ktl::api::format::v_r_32g_32b_32sfloat,
         .offset   = offsetof(kochou::registry::example_dynamic_pipeline::vertex, pos)},
        {.location = 1,
         .binding  = 0,
         .format   = ktl::api::format::v_r_32g_32b_32sfloat,
         .offset   = offsetof(kochou::registry::example_dynamic_pipeline::vertex, color)}};
    ktl::api::pipeline_vertex_input_state_create_info vertex_input = {.vertex_binding_description_count   = 1,
                                                                      .p_vertex_binding_descriptions      = &binding,
                                                                      .vertex_attribute_description_count = 2,
                                                                      .p_vertex_attribute_descriptions    = attributes};

    kochou::registry::example_dynamic_pipeline::input_info dynamic_pipeline_info = {
        .vertex_info     = vertex_input,
        .pipeline_layout = pipeline_layout,
        .shader_modules  = {vertex_shader, fragment_shader},
        .shader_stages   = {vertex_stage, fragment_stage}};

    auto dynamic_pipeline_rc = kochou::registry::example_dynamic_pipeline::make(ctx, std::move(dynamic_pipeline_info));
    if (!dynamic_pipeline_rc.has_value())
    {
        kochou::log::debug("dynamic_pipeline::make failed, rc={}", dynamic_pipeline_rc.error());
        return 0;
    }
    auto dynamic_pipeline = dynamic_pipeline_rc.take_value();

    auto dynamic_rendering_rc = kochou::registry::example_dynamic_rendering::make(ctx, surface);
    if (!dynamic_rendering_rc.has_value())
    {
        kochou::log::error("example_dynamic_rendering::make failed, rc={}", dynamic_rendering_rc.error());
        return 0;
    }
    auto dynamic_rendering = dynamic_rendering_rc.take_value();

    static int  frame_count = 0;
    static auto last_time   = std::chrono::high_resolution_clock::now();

    while (!window.should_close())
    {
        dynamic_rendering->draw(buffer, window.width() * 2, window.height() * 2, dynamic_pipeline); // retina
        window.poll_events();

        frame_count++;
        auto now     = std::chrono::high_resolution_clock::now();
        auto elapsed = std::chrono::duration_cast< std::chrono::seconds >(now - last_time).count();
        if (elapsed >= 1)
        {
            printf("FPS: %.1f\n", frame_count / (float)elapsed);
            frame_count = 0;
            last_time   = now;
        }
    }
    ktl::api::device_wait_idle(kochou::view::device(ctx));

    return 0;
}
