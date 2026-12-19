# PenguinToolbox
一个用C++写的带有神秘内容的Windows控制台小工具箱
企鹅工具箱（Penguin Toolbox）
运行平台：Windows（部分功能需要管理员权限）
系统依赖：kernel32 / user32 / shell32 / advapi32，均为系统自带
功能一览：
1. 系统工具箱：系统信息、版本号、CPU/内存/显卡/BIOS 查询、
进程与驱动列表、dxdiag、chkdsk 修复、sfc 扫描、网络测试。
2. 日常工具箱：第三方站点快捷入口。
3. 幸运值查询：每日运势签文，抽到 100 有奖励。
4. 更换主题：控制台配色方案。
5. 企鹅小铺：用幸运值购买零食与收藏，以及与我交谈。
6. 重置存档：清空进度。
7. 关于作者
存档位置：%APPDATA%\企鹅工具箱\profile.txt

~~单行损坏只会被跳过，不会让程序崩溃，因为我早会料到你们会乱搞存档。~~

文件：
PenguinToolbox.cpp - 主要源文件
README.md - 本文件
beta.exe - 测试用的已编译文件
build.bat - 用于启动build.ps1
build.ps1 - 构建脚本（手动编译，需手动调整g++位置）
profile.txt - 测试存档
