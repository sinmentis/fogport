# GizmoFree for Unreal Engine 5.9

按用户提供的 GizmoFree README 独立重写的编辑器插件，版本 3.0.0。原始概念作者为 liwenhao12；不包含、不加载原 UE 5.6 的两个 DLL，也不是原作者源码的升级版。

模块与引擎兼容信息见[描述符](GizmoFree.uplugin)，按键和视口接管条件见[输入处理器](Source/GizmoFree/Private/GizmoFree.cpp)，变换与撤销语义见[拖动实现](Source/GizmoFree/Private/GizmoFreeDrag.cpp)。

## 操作

在普通关卡视口选中 Actor。开关和灵敏度位于 Project Settings → Plugins → GizmoFree。

| 操作 | 功能 |
| --- | --- |
| Alt + 左键拖动 | 沿相机画面平面移动 |
| Alt + Ctrl + 左键拖动 | 沿世界 Z 轴移动 |
| Alt + 右键拖动 | 旋转；在缩放模式（R）下等比缩放 |
| Alt + 中键拖动 | 绕相机视线旋转 |
| Esc | 取消当前拖动并恢复起始变换 |

松开 Alt 提交，使用 Ctrl + Z / Ctrl + Y 撤销或重做。PIE/SIE 和非关卡视口不接管输入。

[自动化用例](Source/GizmoFree/Private/GizmoFreeTests.cpp)会创建空白地图，只应在独立测试工程中执行；它不替代实际拖动手感评审。
