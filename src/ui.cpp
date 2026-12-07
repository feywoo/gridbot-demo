#include "ui.h"

#include <algorithm>
#include <chrono>
#include <filesystem>
#include <iomanip>
#include <iostream>
#include <sstream>
#include <thread>

#if defined(_WIN32)
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#endif

namespace gridbot {

namespace {

// ANSI 颜色常量
constexpr const char* kReset   = "\033[0m";
constexpr const char* kBold    = "\033[1m";
constexpr const char* kDim     = "\033[2m";
constexpr const char* kCyan    = "\033[96m";
constexpr const char* kBlue    = "\033[94m";
constexpr const char* kYellow  = "\033[93m";
constexpr const char* kGreen   = "\033[92m";
constexpr const char* kRed     = "\033[91m";
constexpr const char* kMagenta = "\033[95m";
constexpr const char* kGray    = "\033[90m";
constexpr const char* kWhite   = "\033[97m";

std::string trimInput(std::string s) {
    if (s.size() >= 3 &&
        static_cast<unsigned char>(s[0]) == 0xEF &&
        static_cast<unsigned char>(s[1]) == 0xBB &&
        static_cast<unsigned char>(s[2]) == 0xBF) {
        s.erase(0, 3);
    }
    const auto a = s.find_first_not_of(" \t\r\n");
    if (a == std::string::npos) {
        return "";
    }
    const auto b = s.find_last_not_of(" \t\r\n");
    return s.substr(a, b - a + 1);
}

std::string makeBar(int value, int maxValue, int width, const char* fillColor) {
    const int clamped = std::clamp(value, 0, maxValue);
    const int filled = (maxValue > 0) ? (clamped * width) / maxValue : 0;
    std::ostringstream oss;
    oss << "[" << fillColor;
    for (int i = 0; i < width; ++i) {
        oss << (i < filled ? '#' : '-');
    }
    oss << kReset << "] " << std::setw(3) << value << "/" << maxValue;
    return oss.str();
}

// 渲染单格 2 字符宽度的带色文本
std::string renderMapCell(const WorldSnapshot& snap, int x, int y) {
    // 1. 优先检查是否有存活机器人
    for (int i = 0; i < 2; ++i) {
        const Robot& bot = snap.bots[static_cast<std::size_t>(i)];
        if (bot.alive() && bot.x() == x && bot.y() == y) {
            // 若该机器人本回合被激光命中，用红底/亮红闪烁强调
            for (const auto& lc : snap.laserBeams) {
                if (lc.x == x && lc.y == y && lc.hitTarget) {
                    return std::string(kBold) + kRed + bot.glyph() + kReset;
                }
            }
            const char* col = (i == 0) ? kCyan : kYellow;
            return std::string(kBold) + col + bot.glyph() + kReset;
        }
    }

    // 2. 检查当回合激光束轨迹
    for (const auto& lc : snap.laserBeams) {
        if (lc.x == x && lc.y == y) {
            return std::string(kBold) + kRed + "**" + kReset;
        }
    }

    // 3. 检查已击毁机器人残骸
    for (int i = 0; i < 2; ++i) {
        const Robot& bot = snap.bots[static_cast<std::size_t>(i)];
        if (!bot.alive() && bot.x() == x && bot.y() == y) {
            return std::string(kRed) + "XX" + kReset;
        }
    }

    // 4. 检查地形与道具实体（多态 glyph() 调用）
    const Entity* item = snap.map.itemAt(x, y);
    if (item) {
        switch (item->kind()) {
            case EntityKind::Wall:
                return std::string(kWhite) + item->glyph() + kReset;
            case EntityKind::Battery:
                return std::string(kBold) + kGreen + item->glyph() + kReset;
            case EntityKind::Trap:
                return std::string(kBold) + kMagenta + item->glyph() + kReset;
            default:
                return item->glyph();
        }
    }

    return std::string(kGray) + ". " + kReset;
}

std::vector<std::string> buildRightPanelLines(const SimulationEngine& engine) {
    const WorldSnapshot& snap = engine.current();
    std::vector<std::string> panel;

    for (int i = 0; i < 2; ++i) {
        const Robot& bot = snap.bots[static_cast<std::size_t>(i)];
        const char* accent = (i == 0) ? kCyan : kYellow;
        const char* hpCol = (bot.hp() > 40) ? kGreen : kRed;

        std::ostringstream hdr;
        hdr << kBold << accent << "+-- [" << bot.tag() << "] " << bot.name() << kReset
            << "  " << (bot.alive() ? (std::string(kGreen) + "(ONLINE)" + kReset)
                                    : (std::string(kRed) + "(DESTROYED)" + kReset));
        panel.push_back(hdr.str());

        std::ostringstream l1;
        l1 << "| HP : " << makeBar(bot.hp(), Robot::kMaxHp, 10, hpCol)
           << "   得分: " << kBold << bot.score() << kReset;
        panel.push_back(l1.str());

        std::ostringstream l2;
        l2 << "| EN : " << makeBar(bot.energy(), Robot::kMaxEnergy, 10, kBlue)
           << "   坐标: (" << bot.x() << "," << bot.y() << ") " << directionName(bot.dir());
        panel.push_back(l2.str());

        std::ostringstream l3;
        l3 << "| 动作: " << accent << bot.lastAction() << kReset
           << "  | 下条策略: " << kDim << engine.script(i).instructionTextAt(bot.pc()) << kReset;
        panel.push_back(l3.str());

        std::ostringstream l4;
        l4 << "| 传感: R0(前格)=" << bot.reg(0)
           << "  R1(瞄准)=" << bot.reg(1)
           << "  R2(方位)=" << bot.reg(2)
           << "  R3(状态)=" << bot.reg(3);
        panel.push_back(l4.str());

        if (i == 0) {
            panel.push_back("");
        }
    }
    return panel;
}

std::vector<std::string> listFilesWithExt(const std::string& folder, const std::string& ext) {
    std::vector<std::string> result;
    namespace fs = std::filesystem;
    std::error_code ec;
    if (!fs::exists(folder, ec)) {
        return result;
    }
    for (const auto& entry : fs::directory_iterator(folder, ec)) {
        if (entry.is_regular_file() && entry.path().extension() == ext) {
            result.push_back(entry.path().generic_string());
        }
    }
    std::sort(result.begin(), result.end());
    return result;
}

} // namespace

void TerminalUI::initConsole() {
#if defined(_WIN32)
    SetConsoleOutputCP(CP_UTF8);
    SetConsoleCP(CP_UTF8);
    HANDLE hOut = GetStdHandle(STD_OUTPUT_HANDLE);
    if (hOut != INVALID_HANDLE_VALUE) {
        DWORD mode = 0;
        if (GetConsoleMode(hOut, &mode)) {
            SetConsoleMode(hOut, mode | ENABLE_VIRTUAL_TERMINAL_PROCESSING);
        }
    }
#endif
}

void TerminalUI::clearScreen() {
    std::cout << "\033[2J\033[H";
}

void TerminalUI::renderDashboard(const SimulationEngine& engine,
                                 bool showDiff,
                                 const std::string& notice) {
    const WorldSnapshot& snap = engine.current();
    const int mapW = snap.map.width();
    const int mapH = snap.map.height();

    std::cout << kBold << kBlue
              << "==========================================================================================\n"
              << "  GridBot 网格机器人策略仿真系统 (Demo) " << kReset
              << "| 地图: " << kBold << snap.map.mapName() << kReset
              << " (" << mapW << "x" << mapH << ")"
              << " | 回合: " << kBold << std::setw(2) << snap.turn << kReset
              << " / " << engine.maxTurns();
    if (engine.isReplayingHistory()) {
        std::cout << "  " << kBold << kMagenta
                  << "[回放帧 " << snap.turn << "/" << engine.latestTurn() << "]" << kReset;
    } else {
        std::cout << "  " << kGreen << "[实时帧]" << kReset;
    }
    std::cout << "\n" << kBold << kBlue
              << "==========================================================================================\n"
              << kReset;

    // 构建左栏地图行（同时存储可见字符宽度以便双栏精确对齐）
    struct LeftLine {
        std::string text;
        int visibleWidth = 0;
    };
    std::vector<LeftLine> leftLines;

    // 顶部列号
    {
        std::ostringstream xHdr;
        xHdr << "    ";
        for (int x = 0; x < mapW; ++x) {
            xHdr << std::setw(2) << (x % 10);
        }
        leftLines.push_back({kDim + xHdr.str() + kReset, 4 + mapW * 2});
    }

    for (int y = 0; y < mapH; ++y) {
        std::ostringstream row;
        row << kDim << std::setw(2) << y << " |" << kReset;
        for (int x = 0; x < mapW; ++x) {
            row << renderMapCell(snap, x, y);
        }
        row << kDim << "|" << kReset;
        leftLines.push_back({row.str(), 5 + mapW * 2});
    }

    leftLines.push_back({"", 0});
    leftLines.push_back({
        std::string(" 图例: ") + kWhite + "##" + kReset + "墙  " +
        kBold + kGreen + "++" + kReset + "能量  " +
        kBold + kMagenta + "^^" + kReset + "陷阱  " +
        kBold + kRed + "**" + kReset + "激光",
        34
    });

    const auto rightLines = buildRightPanelLines(engine);
    const std::size_t totalRows = std::max(leftLines.size(), rightLines.size());
    const int leftColTargetWidth = std::max(36, 8 + mapW * 2);

    for (std::size_t r = 0; r < totalRows; ++r) {
        if (r < leftLines.size()) {
            std::cout << leftLines[r].text;
            const int pad = std::max(2, leftColTargetWidth - leftLines[r].visibleWidth);
            std::cout << std::string(static_cast<std::size_t>(pad), ' ');
        } else {
            std::cout << std::string(static_cast<std::size_t>(leftColTargetWidth), ' ');
        }

        if (r < rightLines.size()) {
            std::cout << rightLines[r];
        }
        std::cout << "\n";
    }

    std::cout << kGray
              << "------------------------------------------------------------------------------------------\n"
              << kReset;

    std::cout << kBold << " [本回合事件] " << kReset << "\n";
    for (const auto& logLine : snap.turnLogs) {
        std::cout << "  - " << logLine << "\n";
    }

    if (showDiff) {
        std::cout << kBold << kMagenta << " [前后帧状态变化对比 (Turn "
                  << std::max(0, snap.turn - 1) << " -> Turn " << snap.turn << ")]" << kReset << "\n";
        for (const auto& d : engine.diffWithPrevious()) {
            std::cout << "  * " << d << "\n";
        }
    }

    if (snap.matchOver) {
        std::cout << kBold << kGreen
                  << " >>> 对局已分出胜负: " << snap.winner << " | " << snap.overReason
                  << (engine.isResultSaved() ? " [战报已存档]" : " [输入 save 可写入历史战报]")
                  << kReset << "\n";
    }

    if (!notice.empty()) {
        std::cout << kYellow << " [提示] " << notice << kReset << "\n";
    }

    std::cout << kGray
              << "------------------------------------------------------------------------------------------\n"
              << kReset;
}

void TerminalUI::renderLeaderboard(const std::vector<MatchRecord>& records,
                                   const std::string& title) {
    std::cout << "\n" << kBold << kBlue
              << "==========================================================================================\n"
              << "  " << title << " (共 " << records.size() << " 条记录)\n"
              << "==========================================================================================\n"
              << kReset;

    if (records.empty()) {
        std::cout << "  暂无符合条件的历史对局记录。\n";
        return;
    }

    std::cout << kBold
              << " 排名 | 对局时间            | 地图             | 对阵双方 (A vs B)            | 比分    | 回合 | 胜方\n"
              << kReset
              << "------+---------------------+------------------+------------------------------+---------+------+------------------\n";

    int rank = 1;
    for (const auto& r : records) {
        std::string matchup = r.botA + " vs " + r.botB;
        if (matchup.size() > 28) {
            matchup = matchup.substr(0, 28);
        }
        std::string scorePair = std::to_string(r.scoreA) + ":" + std::to_string(r.scoreB);

        std::cout << "  #" << std::left << std::setw(2) << rank++ << " | "
                  << std::setw(19) << r.timestamp << " | "
                  << std::setw(16) << r.mapName.substr(0, 16) << " | "
                  << std::setw(28) << matchup << " | "
                  << std::setw(7) << scorePair << " | "
                  << std::setw(4) << r.turns << " | "
                  << kGreen << r.winner << kReset << "\n";
    }
    std::cout << "------------------------------------------------------------------------------------------\n";
}

namespace {

void runSandboxLoop(SimulationEngine& engine, const RecordManager& recordMgr) {
    bool showDiff = false;
    std::string notice = "直接按回车单步推进；输入 b 回退上一回合，r 自动连续运行，d 开关状态对比，q 返回主菜单。";

    while (true) {
        TerminalUI::clearScreen();
        TerminalUI::renderDashboard(engine, showDiff, notice);
        notice.clear();

        std::cout << kBold << " 指令" << kReset
                  << " [Enter/s [N]=推进 | b [N]=回退 | g <T>=跳帧 | r=自动运行 | d=状态对比 | save=存战报 | reset=重置 | q=主菜单]\n"
                  << " gridbot> " << std::flush;

        std::string raw;
        if (!std::getline(std::cin, raw)) {
            break;
        }
        std::string cmdLine = trimInput(raw);

        if (cmdLine.empty()) {
            cmdLine = "s";
        }

        std::istringstream iss(cmdLine);
        std::string cmd;
        iss >> cmd;
        for (char& c : cmd) {
            c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
        }

        if (cmd == "q" || cmd == "quit" || cmd == "menu") {
            break;
        } else if (cmd == "s" || cmd == "step") {
            int n = 1;
            if (iss >> n) {
                n = std::clamp(n, 1, 200);
            }
            const int moved = engine.stepForwardMany(n);
            if (moved == 0) {
                notice = "当前对局已结束，可输入 b 回退回放、save 保存战报或 reset 重新开始。";
            } else if (moved > 1) {
                notice = "已连续推进 " + std::to_string(moved) + " 回合。";
            }
        } else if (cmd == "b" || cmd == "back") {
            int n = 1;
            if (iss >> n) {
                n = std::clamp(n, 1, 200);
            }
            const int backed = engine.stepBackward(n);
            if (backed == 0) {
                notice = "已经处于第 0 回合起点。";
            } else {
                notice = "已回退 " + std::to_string(backed) + " 回合（处于历史回放视图）。";
            }
        } else if (cmd == "g" || cmd == "goto") {
            int target = -1;
            if (!(iss >> target) || !engine.seekTurn(target)) {
                notice = "用法: g <回合号>，有效范围 0 ~ " + std::to_string(engine.latestTurn());
            } else {
                notice = "已跳转至第 " + std::to_string(target) + " 回合快照。";
            }
        } else if (cmd == "d" || cmd == "diff") {
            showDiff = !showDiff;
            notice = showDiff ? "已开启前后回合状态变化对比面板。" : "已隐藏前后回合状态对比面板。";
        } else if (cmd == "r" || cmd == "run") {
            if (engine.current().matchOver && !engine.isReplayingHistory()) {
                notice = "对局已结束，输入 reset 可重置后再次运行。";
                continue;
            }
            while (engine.stepForward()) {
                TerminalUI::clearScreen();
                TerminalUI::renderDashboard(engine, showDiff, "正在自动连续仿真...");
                std::cout << std::flush;
                std::this_thread::sleep_for(std::chrono::milliseconds(220));
                if (engine.current().matchOver && !engine.isReplayingHistory()) {
                    break;
                }
            }
            notice = "自动运行已完成。可输入 b 逐步回退复盘关键交火回合，或输入 save 保存战报。";
        } else if (cmd == "save" || cmd == "w") {
            if (engine.isResultSaved()) {
                notice = "本场对局战报已经保存过了，无需重复写入。";
            } else {
                std::string err;
                if (recordMgr.appendRecord(engine.buildMatchRecord(), err)) {
                    engine.markResultSaved();
                    notice = "战报已成功写入 " + recordMgr.csvPath();
                } else {
                    notice = "保存失败: " + err;
                }
            }
        } else if (cmd == "reset") {
            engine.reset();
            notice = "已重置对局回到第 0 回合。";
        } else {
            notice = "未识别的指令 '" + cmd + "'，请参考下方指令提示。";
        }
    }
}

void promptChooseConfig(const std::string& dataDir,
                        std::string& mapPath,
                        std::string& botAPath,
                        std::string& botBPath,
                        SimulationEngine& engine) {
    const auto maps = listFilesWithExt(dataDir + "/maps", ".map");
    const auto bots = listFilesWithExt(dataDir + "/bots", ".bot");

    auto pickFromList = [](const std::string& title,
                           const std::vector<std::string>& items,
                           const std::string& currentVal) -> std::string {
        std::cout << "\n" << kBold << title << kReset << " (当前: " << currentVal << ")\n";
        for (std::size_t i = 0; i < items.size(); ++i) {
            std::cout << "  [" << (i + 1) << "] " << items[i] << "\n";
        }
        std::cout << "请输入序号选择（直接回车保持不变，或直接输入自定义文件路径）: " << std::flush;
        std::string line;
        if (!std::getline(std::cin, line)) {
            return currentVal;
        }
        line = trimInput(line);
        if (line.empty()) {
            return currentVal;
        }
        try {
            std::size_t pos = 0;
            const int idx = std::stoi(line, &pos);
            if (pos == line.size() && idx >= 1 && idx <= static_cast<int>(items.size())) {
                return items[static_cast<std::size_t>(idx - 1)];
            }
        } catch (...) {
        }
        return line;
    };

    const std::string newMap = pickFromList("1. 选择地图配置文件 (.map)", maps, mapPath);
    const std::string newBotA = pickFromList("2. 选择机器人 A 策略文件 (.bot)", bots, botAPath);
    const std::string newBotB = pickFromList("3. 选择机器人 B 策略文件 (.bot)", bots, botBPath);

    std::string err;
    if (engine.setupMatch(newMap, newBotA, newBotB, SimulationEngine::kDefaultMaxTurns, err)) {
        mapPath = newMap;
        botAPath = newBotA;
        botBPath = newBotB;
        std::cout << kGreen << "\n[成功] 配置已加载: " << engine.current().map.mapName()
                  << " | " << engine.current().bots[0].name()
                  << " vs " << engine.current().bots[1].name() << kReset << "\n";
    } else {
        std::cout << kRed << "\n[加载失败] " << err << "（已保留原配置）" << kReset << "\n";
    }
    std::cout << "按回车键返回主菜单..." << std::flush;
    std::string dummy;
    std::getline(std::cin, dummy);
}

void runRecordsMenu(const RecordManager& recordMgr) {
    while (true) {
        std::string err;
        auto all = recordMgr.loadAll(err);
        auto sorted = RecordManager::sortByScoreDesc(all);

        TerminalUI::clearScreen();
        TerminalUI::renderLeaderboard(sorted, "历史战报排行榜（按最高得分降序排列）");

        std::cout << "\n [k <关键字>] 按机器人或地图名筛选查询  |  [Enter/q] 返回主菜单\n"
                  << " 查询指令> " << std::flush;

        std::string line;
        if (!std::getline(std::cin, line)) {
            break;
        }
        line = trimInput(line);
        if (line.empty() || line == "q" || line == "Q" || line == "0") {
            break;
        }

        std::string kw = line;
        if ((kw.rfind("k ", 0) == 0 || kw.rfind("K ", 0) == 0) && kw.size() > 2) {
            kw = trimInput(kw.substr(2));
        }

        auto filtered = RecordManager::sortByScoreDesc(RecordManager::filterByKeyword(all, kw));
        TerminalUI::renderLeaderboard(filtered, "筛选结果 —— 关键字: \"" + kw + "\"");
        std::cout << "\n按回车键继续..." << std::flush;
        std::string dummy;
        std::getline(std::cin, dummy);
    }
}

} // namespace

void TerminalUI::runInteractiveApp(const std::string& dataDir) {
    initConsole();

    std::string mapPath = dataDir + "/maps/arena.map";
    std::string botAPath = dataDir + "/bots/hunter.bot";
    std::string botBPath = dataDir + "/bots/raider.bot";
    RecordManager recordMgr(dataDir + "/records.csv");

    SimulationEngine engine;
    std::string initErr;
    if (!engine.setupMatch(mapPath, botAPath, botBPath, SimulationEngine::kDefaultMaxTurns, initErr)) {
        std::cerr << kRed << "初始化默认关卡失败: " << initErr << kReset << "\n";
        return;
    }

    std::string menuNotice;
    while (true) {
        clearScreen();
        std::cout << kBold << kBlue
                  << "==============================================================\n"
                  << "          GridBot 网格机器人策略仿真系统 (v0.1 Demo)          \n"
                  << "==============================================================\n"
                  << kReset
                  << "  当前地图 : " << kBold << engine.current().map.mapName() << kReset
                  << " (" << mapPath << ")\n"
                  << "  机器人 A : " << kCyan << engine.current().bots[0].name() << kReset
                  << " (" << botAPath << ")\n"
                  << "  机器人 B : " << kYellow << engine.current().bots[1].name() << kReset
                  << " (" << botBPath << ")\n"
                  << "  当前进度 : 第 " << engine.currentTurn() << " / " << engine.maxTurns() << " 回合\n"
                  << "--------------------------------------------------------------\n"
                  << "  [1] 进入仿真沙盒（单步推进 / 自动运行 / 任意回合回放）\n"
                  << "  [2] 切换地图与机器人策略配置文件 (.map / .bot)\n"
                  << "  [3] 查看历史战报排行榜与关键字查询 (records.csv)\n"
                  << "  [4] 重置当前对局并一键自动播放全场\n"
                  << "  [0] 退出系统\n"
                  << "--------------------------------------------------------------\n";

        if (!menuNotice.empty()) {
            std::cout << kYellow << "  [提示] " << menuNotice << kReset << "\n";
            menuNotice.clear();
        }

        std::cout << "请选择功能编号 [0-4]: " << std::flush;
        std::string choice;
        if (!std::getline(std::cin, choice)) {
            break;
        }
        choice = trimInput(choice);

        if (choice == "0" || choice == "q" || choice == "quit") {
            std::cout << "\n感谢使用 GridBot 网格机器人策略仿真系统，再见！\n";
            break;
        } else if (choice == "1" || choice.empty()) {
            runSandboxLoop(engine, recordMgr);
        } else if (choice == "2") {
            promptChooseConfig(dataDir, mapPath, botAPath, botBPath, engine);
        } else if (choice == "3") {
            runRecordsMenu(recordMgr);
        } else if (choice == "4") {
            engine.reset();
            while (engine.stepForward()) {
                clearScreen();
                renderDashboard(engine, false, "一键全场演示运行中...");
                std::cout << std::flush;
                std::this_thread::sleep_for(std::chrono::milliseconds(220));
                if (engine.current().matchOver) {
                    break;
                }
            }
            std::cout << "\n全场自动演示结束！按回车进入沙盒（可输入 b 倒退回放刚才的对局）..." << std::flush;
            std::string dummy;
            std::getline(std::cin, dummy);
            runSandboxLoop(engine, recordMgr);
        } else {
            menuNotice = "请输入有效的菜单编号 (0 ~ 4)。";
        }
    }
}

int TerminalUI::runAutoDemo(const std::string& dataDir) {
    initConsole();

    const std::string mapPath = dataDir + "/maps/arena.map";
    const std::string botAPath = dataDir + "/bots/hunter.bot";
    const std::string botBPath = dataDir + "/bots/raider.bot";
    RecordManager recordMgr(dataDir + "/records.csv");

    SimulationEngine engine;
    std::string err;
    if (!engine.setupMatch(mapPath, botAPath, botBPath, SimulationEngine::kDefaultMaxTurns, err)) {
        std::cerr << "[ERROR] " << err << "\n";
        return 1;
    }

    std::cout << kBold << "\n>>> [1/3] 初始沙盒加载完成（第 0 回合）\n" << kReset;
    renderDashboard(engine, false);

    // 推进到首次激光交火回合或完赛，捕获关键高光帧
    bool shownFireFrame = false;
    while (engine.stepForward()) {
        if (!shownFireFrame && !engine.current().laserBeams.empty()) {
            std::cout << kBold << "\n>>> [2/3] 实时对抗高光帧（激光瞄准交火 + 传感器状态更新）\n" << kReset;
            renderDashboard(engine, true);
            shownFireFrame = true;
        }
        if (engine.current().matchOver) {
            break;
        }
    }

    std::cout << kBold << "\n>>> [3/3] 终局结算画面 & 历史回退验证\n" << kReset;
    renderDashboard(engine, false);

    const int finalTurn = engine.currentTurn();
    const int backed = engine.stepBackward(2);
    std::cout << kBold << kMagenta
              << "\n>>> [回放测试] 从终局 Turn " << finalTurn << " 一键回退 " << backed
              << " 步至历史快照 Turn " << engine.currentTurn() << "（含前后帧 Diff）:\n"
              << kReset;
    renderDashboard(engine, true);

    std::string loadErr;
    auto sortedRecords = RecordManager::sortByScoreDesc(recordMgr.loadAll(loadErr));
    renderLeaderboard(sortedRecords, "历史战报排行榜读取与排序验证 (data/records.csv)");
    return 0;
}

} // namespace gridbot
