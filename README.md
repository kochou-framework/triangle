# Triangle
Basic framework usage example.
__NOW SUPPORTED ONLY MACOS CAUSE WINDOW COMPONENT__

### Configure
```bash
git submodule update --init --recursive

xmake f --kochou_log_level=5 --kochou_build_mode=debug --ktl_platform=macos --ktl_dylib_path=/usr/local/lib/libvulkan.1.4.304.dylib
```
### Build and run
```bash
xmake run
```

### Result
![image](https://raw.githubusercontent.com/kochou-framework/triangle/refs/heads/main/image.png)
