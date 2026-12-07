#include "rules.h"

#include <algorithm>
#include <cctype>
#include <cmath>
#include <ctime>
#include <fstream>
#include <iomanip>
#include <sstream>

namespace gridbot {

int RuleJudge::scanAdjacent(const GridMap& map,
                            const Robot& self,
                            const Robot& enemy) {
    int dx = 0;
    int dy = 0;
    directionDelta(self.dir(), dx, dy);
    const int tx = self.x() + dx;
    const int ty = self.y() + dy;

    if (!map.inBounds(tx, ty)) {
        return static_cast<int>(EntityKind::Wall);
    }
    if (enemy.alive() && enemy.x() == tx && enemy.y() == ty) {
        return static_cast<int>(EntityKind::Robot);
    }
    const Entity* item = map.itemAt(tx, ty);
    if (!item) {
        return static_cast<int>(EntityKind::Empty);
    }
    return static_cast<int>(item->kind());
}

int RuleJudge::aimEnemyDistance(const GridMap& map,
                                const Robot& self,
                                const Robot& enemy) {
    if (!enemy.alive()) {
        return 0;
    }
    int dx = 0;
    int dy = 0;
    directionDelta(self.dir(), dx, dy);

    for (int step = 1; step <= kLaserRange; ++step) {
        const int tx = self.x() + dx * step;
        const int ty = self.y() + dy * step;
        if (!map.inBounds(tx, ty)) {
            return 0;
        }
        if (enemy.x() == tx && enemy.y() == ty) {
            return step;
        }
        const Entity* item = map.itemAt(tx, ty);
        if (item && item->blocksLaser()) {
            return 0;
        }
    }
    return 0;
}

int RuleJudge::radarBearing(const Robot& self, const Robot& enemy) {
    if (!enemy.alive()) {
        return 0;
    }
    const int vx = enemy.x() - self.x();
    const int vy = enemy.y() - self.y();

    int fx = 0;
    int fy = 0;
    directionDelta(self.dir(), fx, fy);
    // 右侧法向量 (在屏幕坐标系 x向右、y向下 中，右转90度为 (-fy, fx))
    const int rx = -fy;
    const int ry = fx;

    const int forwardProj = vx * fx + vy * fy;
    const int rightProj = vx * rx + vy * ry;

    if (forwardProj > 0 && std::abs(rightProj) <= forwardProj) {
        return 0; // 正前方扇区
    }
    if (rightProj > 0) {
        return 1; // 偏右，建议右转
    }
    if (rightProj < 0) {
        return 3; // 偏左，建议左转
    }
    return 2; // 正后方
}

std::string RuleJudge::applyMove(GridMap& map, Robot& self, const Robot& enemy) {
    std::ostringstream log;
    log << "[" << self.tag() << ":" << self.name() << "] ";

    if (self.energy() < kMoveCost) {
        self.modifyEnergy(4);
        self.setLastAction("MOVE(能量不足->微充)");
        log << "能量不足无法移动，原地微充 +4 EN";
        return log.str();
    }

    int dx = 0;
    int dy = 0;
    directionDelta(self.dir(), dx, dy);
    const int nx = self.x() + dx;
    const int ny = self.y() + dy;

    self.modifyEnergy(-kMoveCost);

    if (!map.inBounds(nx, ny)) {
        self.setLastAction("MOVE(越界阻挡)");
        log << "尝试移动至边界外被阻挡";
        return log.str();
    }

    if (enemy.alive() && enemy.x() == nx && enemy.y() == ny) {
        self.setLastAction("MOVE(机体碰撞)");
        log << "前进受阻：目标格 (" << nx << "," << ny << ") 已被敌机占据";
        return log.str();
    }

    Entity* item = map.itemAt(nx, ny);
    if (item && !item->isPassable()) {
        self.setLastAction("MOVE(撞墙阻挡)");
        log << "撞上墙体 (" << nx << "," << ny << ")，位置未变";
        return log.str();
    }

    self.setPosition(nx, ny);
    self.setLastAction("MOVE -> (" + std::to_string(nx) + "," + std::to_string(ny) + ")");
    log << "移动至 (" << nx << "," << ny << ")";

    if (item && item->active()) {
        if (item->kind() == EntityKind::Battery) {
            auto* bat = static_cast<BatteryEntity*>(item);
            self.modifyEnergy(bat->energyBonus());
            self.addScore(bat->scoreBonus());
            bat->deactivate();
            log << "，拾取能量块 (+" << bat->energyBonus() << " EN, +" << bat->scoreBonus() << " 分)";
        } else if (item->kind() == EntityKind::Trap) {
            auto* trap = static_cast<TrapEntity*>(item);
            self.modifyHp(-trap->damage());
            trap->deactivate();
            log << "，触发脉冲陷阱 (-" << trap->damage() << " HP!)";
        }
    }
    return log.str();
}

std::string RuleJudge::applyTurn(Robot& self, Direction newDir, const std::string& label) {
    if (self.energy() >= kTurnCost) {
        self.modifyEnergy(-kTurnCost);
    }
    self.setDir(newDir);
    self.setLastAction("TURN " + label);
    std::ostringstream log;
    log << "[" << self.tag() << ":" << self.name() << "] 转向 " << label
        << "，当前朝向 " << directionArrow(newDir);
    return log.str();
}

std::string RuleJudge::applyWait(Robot& self) {
    self.modifyEnergy(kWaitRecharge);
    self.setLastAction("WAIT (+15 EN)");
    std::ostringstream log;
    log << "[" << self.tag() << ":" << self.name() << "] 原地蓄能 +" << kWaitRecharge
        << " EN (当前 " << self.energy() << ")";
    return log.str();
}

std::string RuleJudge::applyFire(const GridMap& map,
                                 Robot& self,
                                 Robot& enemy,
                                 std::vector<LaserCell>& outBeam) {
    std::ostringstream log;
    log << "[" << self.tag() << ":" << self.name() << "] ";

    if (self.energy() < kLaserCost) {
        self.modifyEnergy(6);
        self.setLastAction("FIRE(缺能->蓄能)");
        log << "发射激光能量不足，自动转为紧急蓄能 +6 EN";
        return log.str();
    }

    self.modifyEnergy(-kLaserCost);
    int dx = 0;
    int dy = 0;
    directionDelta(self.dir(), dx, dy);

    for (int step = 1; step <= kLaserRange; ++step) {
        const int tx = self.x() + dx * step;
        const int ty = self.y() + dy * step;
        if (!map.inBounds(tx, ty)) {
            break;
        }
        if (enemy.alive() && enemy.x() == tx && enemy.y() == ty) {
            outBeam.push_back(LaserCell{tx, ty, true});
            enemy.modifyHp(-kLaserDamage);
            self.addScore(kLaserHitScore);
            if (!enemy.alive()) {
                self.addScore(40); // 击毁奖励
            }
            self.setLastAction("FIRE [命中敌机!]");
            log << "发射激光命中 [" << enemy.tag() << ":" << enemy.name()
                << "] (-" << kLaserDamage << " HP, +" << kLaserHitScore << " 分)";
            if (!enemy.alive()) {
                log << " -> 敌机已被击毁!";
            }
            return log.str();
        }
        const Entity* item = map.itemAt(tx, ty);
        if (item && item->blocksLaser()) {
            break;
        }
        outBeam.push_back(LaserCell{tx, ty, false});
    }

    self.setLastAction("FIRE (未命中)");
    log << "发射激光未命中目标";
    return log.str();
}

bool RuleJudge::checkMatchOver(const std::array<Robot, 2>& bots,
                               int turn,
                               int maxTurns,
                               std::string& outWinner,
                               std::string& outReason) {
    const bool aAlive = bots[0].alive();
    const bool bAlive = bots[1].alive();

    if (!aAlive && !bAlive) {
        outWinner = "平局 (Draw)";
        outReason = "双方同归于尽";
        return true;
    }
    if (!bAlive) {
        outWinner = bots[0].name() + " (A)";
        outReason = "击毁敌方机体获胜";
        return true;
    }
    if (!aAlive) {
        outWinner = bots[1].name() + " (B)";
        outReason = "击毁敌方机体获胜";
        return true;
    }
    if (turn >= maxTurns) {
        const int totalA = bots[0].score() + bots[0].hp();
        const int totalB = bots[1].score() + bots[1].hp();
        if (totalA > totalB) {
            outWinner = bots[0].name() + " (A)";
            outReason = "达到回合上限，综合得分领先 (" + std::to_string(totalA) + " vs " + std::to_string(totalB) + ")";
        } else if (totalB > totalA) {
            outWinner = bots[1].name() + " (B)";
            outReason = "达到回合上限，综合得分领先 (" + std::to_string(totalB) + " vs " + std::to_string(totalA) + ")";
        } else {
            outWinner = "平局 (Draw)";
            outReason = "达到回合上限，双方综合得分相同";
        }
        return true;
    }
    return false;
}

RecordManager::RecordManager(std::string csvPath) : csvPath_(std::move(csvPath)) {}

bool RecordManager::appendRecord(const MatchRecord& rec, std::string& errorMsg) const {
    bool writeHeader = false;
    {
        std::ifstream check(csvPath_);
        if (!check.good() || check.peek() == std::ifstream::traits_type::eof()) {
            writeHeader = true;
        }
    }

    std::ofstream fout(csvPath_, std::ios::app);
    if (!fout.is_open()) {
        errorMsg = "无法写入战报文件: " + csvPath_;
        return false;
    }

    if (writeHeader) {
        fout << "timestamp,map,bot_a,bot_b,score_a,score_b,hp_a,hp_b,turns,winner\n";
    }

    fout << rec.timestamp << ","
         << rec.mapName << ","
         << rec.botA << ","
         << rec.botB << ","
         << rec.scoreA << ","
         << rec.scoreB << ","
         << rec.hpA << ","
         << rec.hpB << ","
         << rec.turns << ","
         << rec.winner << "\n";
    return true;
}

std::vector<MatchRecord> RecordManager::loadAll(std::string& errorMsg) const {
    std::vector<MatchRecord> records;
    std::ifstream fin(csvPath_);
    if (!fin.is_open()) {
        errorMsg = "战报文件尚不存在: " + csvPath_;
        return records;
    }

    std::string line;
    int lineNo = 0;
    while (std::getline(fin, line)) {
        ++lineNo;
        if (line.empty()) {
            continue;
        }
        if (!line.empty() && line.back() == '\r') {
            line.pop_back();
        }
        if (lineNo == 1 && line.rfind("timestamp,", 0) == 0) {
            continue;
        }

        std::stringstream ss(line);
        std::vector<std::string> cols;
        std::string cell;
        while (std::getline(ss, cell, ',')) {
            cols.push_back(cell);
        }
        if (cols.size() < 10) {
            continue;
        }

        try {
            MatchRecord rec;
            rec.timestamp = cols[0];
            rec.mapName = cols[1];
            rec.botA = cols[2];
            rec.botB = cols[3];
            rec.scoreA = std::stoi(cols[4]);
            rec.scoreB = std::stoi(cols[5]);
            rec.hpA = std::stoi(cols[6]);
            rec.hpB = std::stoi(cols[7]);
            rec.turns = std::stoi(cols[8]);
            rec.winner = cols[9];
            records.push_back(std::move(rec));
        } catch (...) {
            continue;
        }
    }
    return records;
}

std::vector<MatchRecord> RecordManager::sortByScoreDesc(std::vector<MatchRecord> list) {
    std::sort(list.begin(), list.end(), [](const MatchRecord& a, const MatchRecord& b) {
        if (a.topScore() != b.topScore()) {
            return a.topScore() > b.topScore();
        }
        return a.turns < b.turns;
    });
    return list;
}

std::vector<MatchRecord> RecordManager::filterByKeyword(const std::vector<MatchRecord>& list,
                                                       const std::string& keyword) {
    auto toLower = [](std::string s) {
        for (char& c : s) {
            c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
        }
        return s;
    };
    const std::string kw = toLower(keyword);
    std::vector<MatchRecord> out;
    for (const auto& rec : list) {
        if (toLower(rec.mapName).find(kw) != std::string::npos ||
            toLower(rec.botA).find(kw) != std::string::npos ||
            toLower(rec.botB).find(kw) != std::string::npos ||
            toLower(rec.winner).find(kw) != std::string::npos) {
            out.push_back(rec);
        }
    }
    return out;
}

std::string RecordManager::currentTimestamp() {
    const std::time_t now = std::time(nullptr);
    std::tm localTm{};
#if defined(_WIN32)
    localtime_s(&localTm, &now);
#else
    localtime_r(&now, &localTm);
#endif
    std::ostringstream oss;
    oss << std::put_time(&localTm, "%Y-%m-%d %H:%M:%S");
    return oss.str();
}

} // namespace gridbot
