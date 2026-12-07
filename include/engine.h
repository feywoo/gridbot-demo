#pragma once

#include "rules.h"
#include "world.h"

#include <array>
#include <string>
#include <vector>

namespace gridbot {

// 策略指令操作码
enum class OpCode {
    Scan,   // SCAN Rx          : 检测正前方 1 格实体
    Aim,    // AIM Rx           : 检测激光射程内敌机距离
    Radar,  // RADAR Rx         : 检测敌机相对方位
    StatHp, // STAT Rx, HP      : 读取自身 HP
    StatEn, // STAT Rx, EN      : 读取自身 Energy
    Set,    // SET Rx, imm      : 寄存器赋值
    Add,    // ADD Rx, imm      : 寄存器加法
    Jeq,    // JEQ Rx, imm, lbl : 条件跳转 (==)
    Jne,    // JNE Rx, imm, lbl : 条件跳转 (!=)
    Jgt,    // JGT Rx, imm, lbl : 条件跳转 (>)
    Jlt,    // JLT Rx, imm, lbl : 条件跳转 (<)
    Jmp,    // JMP lbl          : 无条件跳转
    Move,   // MOVE             : 前进 1 格（终结动作）
    Turn,   // TURN L/R/B       : 转向（终结动作）
    Fire,   // FIRE             : 发射激光（终结动作）
    Wait    // WAIT             : 原地蓄能（终结动作）
};

struct Instruction {
    OpCode op = OpCode::Wait;
    int reg = 0;        // 寄存器 0..3
    int imm = 0;        // 立即数或转向参数 (0=LEFT, 1=RIGHT, 2=BACK)
    int targetPc = -1;  // 跳转目标下标
    int sourceLine = 0; // .bot 行号
    std::string rawText;
};

class StrategyScript {
private:
    std::string botName_ = "DefaultBot";
    std::string filePath_;
    std::vector<Instruction> code_;

public:
    bool loadFromFile(const std::string& path, std::string& errorMsg);

    const std::string& botName() const { return botName_; }
    const std::string& filePath() const { return filePath_; }
    const std::vector<Instruction>& code() const { return code_; }
    bool empty() const { return code_.empty(); }
    std::string instructionTextAt(int pc) const;
};

// 全量战场快照（用于任意回合回退回放与前后帧状态比对）
struct WorldSnapshot {
    int turn = 0;
    GridMap map;
    std::array<Robot, 2> bots;
    std::vector<LaserCell> laserBeams;
    std::vector<std::string> turnLogs;
    bool matchOver = false;
    std::string winner;
    std::string overReason;

    WorldSnapshot(int t, const GridMap& m, const std::array<Robot, 2>& b)
        : turn(t), map(m), bots(b) {}
};

// ============================================================
// 模块二（组长）：核心仿真调度与历史快照回放引擎
// ============================================================
class SimulationEngine {
public:
    static constexpr int kDefaultMaxTurns = 40;
    static constexpr int kMaxMicroStepsPerTurn = 24;

private:
    GridMap initialMap_;
    std::array<StrategyScript, 2> scripts_;
    std::vector<WorldSnapshot> history_;
    int cursor_ = 0;
    int maxTurns_ = kDefaultMaxTurns;
    bool resultSaved_ = false;

    std::string stepSingleRobot(GridMap& map,
                                Robot& self,
                                Robot& enemy,
                                const StrategyScript& script,
                                std::vector<LaserCell>& beams);

public:
    SimulationEngine() = default;

    bool setupMatch(const std::string& mapPath,
                    const std::string& botAPath,
                    const std::string& botBPath,
                    int maxTurns,
                    std::string& errorMsg);

    void reset();
    bool stepForward();
    int stepForwardMany(int steps);
    int stepBackward(int steps = 1);
    bool seekTurn(int targetTurn);

    const WorldSnapshot& current() const {
        return history_.at(static_cast<std::size_t>(cursor_));
    }
    int currentTurn() const { return current().turn; }
    int latestTurn() const { return static_cast<int>(history_.size()) - 1; }
    int maxTurns() const { return maxTurns_; }
    bool isReplayingHistory() const { return cursor_ < latestTurn(); }

    const StrategyScript& script(int botId) const {
        return scripts_.at(static_cast<std::size_t>(botId));
    }

    std::vector<std::string> diffWithPrevious() const;
    MatchRecord buildMatchRecord() const;
    bool isResultSaved() const { return resultSaved_; }
    void markResultSaved() { resultSaved_ = true; }
};

} // namespace gridbot
