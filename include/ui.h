#pragma once

#include "engine.h"
#include "rules.h"

#include <string>
#include <vector>

namespace gridbot {

// ============================================================
// 模块四（成员 C）：终端双栏可视化渲染与交互菜单界面
// ============================================================
class TerminalUI {
public:
    // 初始化 Windows UTF-8 编码与 ANSI 虚拟终端色彩支持
    static void initConsole();

    // 清屏或复位光标
    static void clearScreen();

    // 渲染沙盒双栏主画面（左：二维网格地图；右：双方机器人实时状态面板；下：回合日志）
    static void renderDashboard(const SimulationEngine& engine,
                                bool showDiff = false,
                                const std::string& notice = "");

    // 渲染历史战报排行榜表格
    static void renderLeaderboard(const std::vector<MatchRecord>& records,
                                  const std::string& title);

    // 启动主菜单持续交互循环（直至用户选择退出）
    static void runInteractiveApp(const std::string& dataDir);

    // 命令行一键非交互演示模式（--demo，用于快速展示与自测）
    static int runAutoDemo(const std::string& dataDir);
};

} // namespace gridbot
