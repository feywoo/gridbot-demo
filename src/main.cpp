#include "ui.h"

#include <filesystem>
#include <iostream>
#include <string>

namespace {

// 自动定位 data 目录，兼容在项目根目录或 build/ 子目录下直接运行 exe
std::string locateDataDir(const char* argv0) {
    namespace fs = std::filesystem;
    std::error_code ec;

    if (fs::exists("data/maps", ec)) {
        return "data";
    }
    if (fs::exists("../data/maps", ec)) {
        return "../data";
    }
    if (argv0 != nullptr) {
        const fs::path exeDir = fs::absolute(fs::path(argv0), ec).parent_path();
        if (fs::exists(exeDir / "data" / "maps", ec)) {
            return (exeDir / "data").generic_string();
        }
        if (fs::exists(exeDir.parent_path() / "data" / "maps", ec)) {
            return (exeDir.parent_path() / "data").generic_string();
        }
    }
    return "data";
}

} // namespace

int main(int argc, char* argv[]) {
    const std::string dataDir = locateDataDir(argc > 0 ? argv[0] : nullptr);

    for (int i = 1; i < argc; ++i) {
        const std::string arg = argv[i];
        if (arg == "--demo") {
            return gridbot::TerminalUI::runAutoDemo(dataDir);
        }
        if (arg == "--help" || arg == "-h") {
            gridbot::TerminalUI::initConsole();
            std::cout << "GridBot 网格机器人策略仿真系统 (Demo)\n"
                      << "用法:\n"
                      << "  gridbot.exe          启动交互式主菜单与沙盒控制台\n"
                      << "  gridbot.exe --demo   运行全流程自动演示（地图对抗 + 历史回退 + 战报排序）\n";
            return 0;
        }
    }

    gridbot::TerminalUI::runInteractiveApp(dataDir);
    return 0;
}
