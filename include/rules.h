#pragma once

#include "world.h"

#include <array>
#include <string>
#include <utility>
#include <vector>

namespace gridbot {

// 激光轨迹格点（用于终端当前回合高亮渲染）
struct LaserCell {
    int x = 0;
    int y = 0;
    bool hitTarget = false;
};

// 单场对局历史战报结构体（持久化至 CSV 文件）
struct MatchRecord {
    std::string timestamp;
    std::string mapName;
    std::string botA;
    std::string botB;
    int scoreA = 0;
    int scoreB = 0;
    int hpA = 0;
    int hpB = 0;
    int turns = 0;
    std::string winner;

    int topScore() const { return scoreA >= scoreB ? scoreA : scoreB; }
};

// ============================================================
// 模块三（成员 B）：回合规则结算与历史战报数据持久化
// ============================================================
class RuleJudge {
public:
    static constexpr int kLaserRange = 6;
    static constexpr int kLaserCost = 12;
    static constexpr int kLaserDamage = 25;
    static constexpr int kLaserHitScore = 30;
    static constexpr int kMoveCost = 2;
    static constexpr int kTurnCost = 1;
    static constexpr int kWaitRecharge = 15;

    // 传感器 1：检测正前方相邻 1 格实体类别 (0空/1墙/2电池/3陷阱/4敌机)
    static int scanAdjacent(const GridMap& map,
                            const Robot& self,
                            const Robot& enemy);

    // 传感器 2：激光瞄准线检测，返回无墙阻挡的敌机距离 (0=未锁定, 1..kLaserRange)
    static int aimEnemyDistance(const GridMap& map,
                                const Robot& self,
                                const Robot& enemy);

    // 传感器 3：敌机相对方位 (0=正前扇区, 1=右侧, 2=后方, 3=左侧)
    static int radarBearing(const Robot& self, const Robot& enemy);

    // 动作结算：移动、转向、蓄能、激光射击
    static std::string applyMove(GridMap& map, Robot& self, const Robot& enemy);
    static std::string applyTurn(Robot& self, Direction newDir, const std::string& label);
    static std::string applyWait(Robot& self);
    static std::string applyFire(const GridMap& map,
                                 Robot& self,
                                 Robot& enemy,
                                 std::vector<LaserCell>& outBeam);

    // 对局结束与胜方判定
    static bool checkMatchOver(const std::array<Robot, 2>& bots,
                               int turn,
                               int maxTurns,
                               std::string& outWinner,
                               std::string& outReason);
};

// 历史战报持久化与排序查询管理器
class RecordManager {
private:
    std::string csvPath_;

public:
    explicit RecordManager(std::string csvPath);

    const std::string& csvPath() const { return csvPath_; }

    // 追加保存一条对局记录
    bool appendRecord(const MatchRecord& rec, std::string& errorMsg) const;

    // 读取全部历史战报
    std::vector<MatchRecord> loadAll(std::string& errorMsg) const;

    // 按最高得分降序排序（同分按回合数更少优先）
    static std::vector<MatchRecord> sortByScoreDesc(std::vector<MatchRecord> list);

    // 按机器人名称或地图名关键字筛选查询
    static std::vector<MatchRecord> filterByKeyword(const std::vector<MatchRecord>& list,
                                                    const std::string& keyword);

    // 生成当前时间戳字符串
    static std::string currentTimestamp();
};

} // namespace gridbot
