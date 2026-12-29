# Track Directory Browser

A standalone fooyin plugin that adds a folder browser with a sortable **Track #** column. With that column selected, opening a song starts there and continues in the displayed track order. Files without track numbers follow the tagged files.

## Build and install

Use a fooyin SDK and Qt toolchain compatible with your installed fooyin version. The SDK is published with [fooyin releases](https://github.com/fooyin/fooyin/releases). See the [SDK guide](https://github.com/fooyin/fooyin/blob/master/SDK.md) for platform prerequisites and ABI compatibility.

From this directory:

```sh
cmake -S . -B build -G Ninja -DCMAKE_BUILD_TYPE=Release -DCMAKE_PREFIX_PATH=/path/to/fooyin-sdk
cmake --build build --target package_plugin
```

Import the resulting `fooyin-track-directory-browser-<platform>.fyplugin` through fooyin's plugin settings. In Layout Editing Mode, add **Track Directory Browser** where you want it. The original **Directory Browser** is still available as a separate widget.
