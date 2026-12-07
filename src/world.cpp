#include "world.h"

#include <algorithm>
#include <fstream>
#include <sstream>

namespace gridbot {

Direction turnLeft(Direction dir) {
    return static_cast<Direction>((static_cast<int>(dir) + 3) % 4);
}

Direction turnRight(Direction dir) {
    return static_cast<Direction>((static_cast<int>(dir) + 1) % 4);
}

Direction turnBack(Direction dir) {
    return static_cast<Direction>((static_cast<int>(dir) + 2) % 4);
}

void directionDelta(Direction dir, int& dx, int& dy) {
    dx = 0;
    dy = 0;
    switch (dir) {
        case Direction::Up:    dy = -1; break;
        case Direction::Right: dx = 1;  break;
        case Direction::Down:  dy = 1;  break;
        case Direction::Left:  dx = -1; break;
    }
}

std::string directionName(Direction dir) {
    switch (dir) {
        case Direction::Up:    return "UP   (^)";
        case Direction::Right: return "RIGHT(>)";
        case Direction::Down:  return "DOWN (v)";
        case Direction::Left:  return "LEFT (<)";
    }
    return "RIGHT(>)";
}

std::string directionArrow(Direction dir) {
    switch (dir) {
        case Direction::Up:    return "^";
        case Direction::Right: return ">";
        case Direction::Down:  return "v";
        case Direction::Left:  return "<";
    }
    return ">";
}

Robot::Robot(int id, std::string name, int x, int y, Direction dir)
    : Entity(x, y), id_(id), name_(std::move(name)), dir_(dir) {}

void Robot::modifyHp(int delta) {
    hp_ = std::clamp(hp_ + delta, 0, kMaxHp);
    if (hp_ == 0) {
        active_ = false;
    }
}

void Robot::modifyEnergy(int delta) {
    energy_ = std::clamp(energy_ + delta, 0, kMaxEnergy);
}

std::string Robot::glyph() const {
    if (!alive()) {
        return "XX";
    }
    std::string s;
    s.push_back(tag());
    s += directionArrow(dir_);
    return s;
}

GridMap::GridMap(const GridMap& other)
    : mapName_(other.mapName_),
      sourcePath_(other.sourcePath_),
      width_(other.width_),
      height_(other.height_),
      spawns_(other.spawns_) {
    items_.reserve(other.items_.size());
    for (const auto& item : other.items_) {
        if (item) {
            items_.push_back(item->clone());
        }
    }
}

GridMap& GridMap::operator=(const GridMap& other) {
    if (this == &other) {
        return *this;
    }
    mapName_ = other.mapName_;
    sourcePath_ = other.sourcePath_;
    width_ = other.width_;
    height_ = other.height_;
    spawns_ = other.spawns_;
    items_.clear();
    items_.reserve(other.items_.size());
    for (const auto& item : other.items_) {
        if (item) {
            items_.push_back(item->clone());
        }
    }
    return *this;
}

namespace {

std::string trim(const std::string& s) {
    const auto first = s.find_first_not_of(" \t\r\n");
    if (first == std::string::npos) {
        return "";
    }
    const auto last = s.find_last_not_of(" \t\r\n");
    return s.substr(first, last - first + 1);
}

} // namespace

bool GridMap::loadFromFile(const std::string& filePath, std::string& errorMsg) {
    std::ifstream fin(filePath);
    if (!fin.is_open()) {
        errorMsg = "无法打开地图文件: " + filePath;
        return false;
    }

    std::string parsedName = "Unnamed Map";
    std::vector<std::string> gridRows;
    std::string rawLine;
    int lineNo = 0;

    while (std::getline(fin, rawLine)) {
        ++lineNo;
        // 去除 UTF-8 BOM（若存在）
        if (lineNo == 1 && rawLine.size() >= 3 &&
            static_cast<unsigned char>(rawLine[0]) == 0xEF &&
            static_cast<unsigned char>(rawLine[1]) == 0xBB &&
            static_cast<unsigned char>(rawLine[2]) == 0xBF) {
            rawLine.erase(0, 3);
        }

        std::string line = trim(rawLine);
        if (line.empty() || line[0] == ';') {
            continue;
        }
        if (line.rfind("NAME:", 0) == 0) {
            parsedName = trim(line.substr(5));
            continue;
        }
        gridRows.push_back(line);
    }

    if (gridRows.size() < 4) {
        errorMsg = "地图行数过少（至少需要 4 行）: " + filePath;
        return false;
    }

    const int h = static_cast<int>(gridRows.size());
    const int w = static_cast<int>(gridRows[0].size());
    if (w < 4) {
        errorMsg = "地图列数过少（至少需要 4 列）: " + filePath;
        return false;
    }

    std::vector<std::unique_ptr<Entity>> loadedItems;
    std::array<SpawnPoint, 2> loadedSpawns{};
    bool hasSpawnA = false;
    bool hasSpawnB = false;

    for (int y = 0; y < h; ++y) {
        if (static_cast<int>(gridRows[static_cast<std::size_t>(y)].size()) != w) {
            std::ostringstream oss;
            oss << "地图第 " << (y + 1) << " 行长度不一致（期望 " << w << " 列）";
            errorMsg = oss.str();
            return false;
        }
        for (int x = 0; x < w; ++x) {
            const char ch = gridRows[static_cast<std::size_t>(y)][static_cast<std::size_t>(x)];
            switch (ch) {
                case '.':
                    break;
                case '#':
                    loadedItems.push_back(std::make_unique<WallEntity>(x, y));
                    break;
                case '+':
                    loadedItems.push_back(std::make_unique<BatteryEntity>(x, y));
                    break;
                case '^':
                    loadedItems.push_back(std::make_unique<TrapEntity>(x, y));
                    break;
                case '1':
                case 'A':
                    loadedSpawns[0] = SpawnPoint{x, y, Direction::Right};
                    hasSpawnA = true;
                    break;
                case '2':
                case 'B':
                    loadedSpawns[1] = SpawnPoint{x, y, Direction::Left};
                    hasSpawnB = true;
                    break;
                default: {
                    std::ostringstream oss;
                    oss << "地图包含非法字符 '" << ch << "' 位于坐标 (" << x << ", " << y << ")";
                    errorMsg = oss.str();
                    return false;
                }
            }
        }
    }

    if (!hasSpawnA || !hasSpawnB) {
        errorMsg = "地图必须同时包含两个机器人的出生点 '1'(或'A') 与 '2'(或'B')";
        return false;
    }

    mapName_ = parsedName;
    sourcePath_ = filePath;
    width_ = w;
    height_ = h;
    items_ = std::move(loadedItems);
    spawns_ = loadedSpawns;
    return true;
}

bool GridMap::inBounds(int x, int y) const {
    return x >= 0 && x < width_ && y >= 0 && y < height_;
}

Entity* GridMap::itemAt(int x, int y) {
    for (auto& item : items_) {
        if (item && item->active() && item->x() == x && item->y() == y) {
            return item.get();
        }
    }
    return nullptr;
}

const Entity* GridMap::itemAt(int x, int y) const {
    for (const auto& item : items_) {
        if (item && item->active() && item->x() == x && item->y() == y) {
            return item.get();
        }
    }
    return nullptr;
}

int GridMap::countActiveKind(EntityKind kind) const {
    int count = 0;
    for (const auto& item : items_) {
        if (item && item->active() && item->kind() == kind) {
            ++count;
        }
    }
    return count;
}

} // namespace gridbot
