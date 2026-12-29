# 环境变量

flakewm合成器支持多个环境变量，可对内部流程进行修改。

## 日志

* *KYWC_LOG_LEVEL*：设置日志等级，可选值为：DEBUG|INFO|WARN|ERROR|FATAL|SILENT

## 显示

* *KYWC_BACKEND*：设置显示后端，可选值为：fbdev
* *KYWC_FB_DEVICES*：设置FBDEV后端输出节点，如/dev/fb0:/dev/fb1
* *WLR_DRM_DEVICES*：设置DRM后端输出节点，如/dev/dri/card1:/dev/dri/card0，第一个设备为默认渲染设备。设置后不再处理显卡热插拔，且优先于FLAKEWM_PRIMARY_GPU
* *FLAKEWM_PRIMARY_GPU*：选择渲染所有输出的主显卡，重新登录后生效，其他显卡上的输出由主显卡渲染后拷贝显示。可以是设备节点（如/dev/dri/by-path/pci-0000:03:00.0-card）、PCI地址（如0000:03:00.0或pci-0000_03_00_0）或内核驱动名（如amdgpu）。优先于config.json里的gpu.primary；找不到时使用默认主显卡。注意：flakewm退出时会重写用户的config.json，请在注销后修改gpu.primary，或修改/etc/flakewm/config.json

## 渲染

* *KYWC_RENDERER*：设置渲染后端，可选值为：gl，gles2，pixman，vulkan
* *KYWC_EGL_NO_MODIFIERS*：关闭egl中的modifiers支持
* *KYWC_RENDERER_ALLOW_SOFTWARE*：允许使用软件渲染器，如llvmpipe

## 输出

* *KYWC_USE_LAYOUT_MANAGER*：使用合成器内部的屏幕配置管理，默认关闭
* *KYWC_SOFTWARE_GAMMA*：强制使用软件伽马，默认关闭

## 应用

这部分环境变量供应用程序使用，例如vkcube，glmark2，glxgears，glxinfo等

* *DRI_PRIME*：为应用指定渲染设备，值为pci-area_bus_dev_func，如pci-0000_01_00_0
* *__VK_LAYER_NV_optimus*：VULKAN的加速卡限制为NVIDIA或者非NVIDIA，可选值为：NVIDIA_only|non_NVIDIA_only
* *__NV_PRIME_RENDER_OFFLOAD*：VULKAN或者EGL的加速卡是否首选NVIDIA GPU，可选值为：0|1
* *__GLX_VENDOR_LIBRARY_NAME*：指定GLX的渲染库，如nvidia

## 其他

* *XCURSOR_THEME*：设置光标主题 
* *XCURSOR_SIZE*：设置光标大小
