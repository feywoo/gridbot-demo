#include "engine.h"

#include <algorithm>
#include <cctype>
#include <fstream>
#include <sstream>
#include <unordered_map>

namespace gridbot {

namespace {

std::string trimStr(const std::string& s) {
    const auto first = s.find_first_not_of(" \t\r\n");
    if (first == std::string::npos) {
        return "";
    }
    const auto last = s.find_last_not_of(" \t\r\n");
    return s.substr(first, last - first + 1);
}

std::string upperStr(std::string s) {
    for (char& c : s) {
        c = static_cast<char>(std::toupper(static_cast<unsigned char>(c)));
    }
    return s;
}

std::vector<std::string> tokenizeLine(const std::string& line) {
    std::string cleaned = line;
    for (char& c : cleaned) {
        if (c == ',') {
            c = ' ';
        }
    }
    std::istringstream iss(cleaned);
    std::vector<std::string> tokens;
    std::string tok;
    while (iss >> tok) {
        tokens.push_back(tok);
    }
    return tokens;
}

bool parseRegIndex(const std::string& tok, int& outReg) {
    std::string u = upperStr(tok);
    if (u.size() == 2 && u[0] == 'R' && u[1] >= '0' && u[1] <= '3') {
        outReg = u[1] - '0';
        return true;
    }
    return false;
}

bool parseIntSafe(const std::string& tok, int& outVal) {
    try {
        std::size_t pos = 0;
        const int v = std::stoi(tok, &pos);
        if (pos != tok.size()) {
            return false;
        }
        outVal = v;
        return true;
    } catch (...) {
        return false;
    }
}

} // namespace

bool StrategyScript::loadFromFile(const std::string& path, std::string& errorMsg) {
    std::ifstream fin(path);
    if (!fin.is_open()) {
        errorMsg = "无法打开策略配置文件: " + path;
        return false;
    }

    std::string parsedName = "Bot";
    std::unordered_map<std::string, int> labels;
    struct PendingJump {
        int codeIndex = 0;
        std::string label;
        int lineNo = 0;
    };
    std::vector<PendingJump> pendingJumps;
    std::vector<Instruction> parsedCode;

    std::string raw;
    int lineNo = 0;
    while (std::getline(fin, raw)) {
        ++lineNo;
        if (lineNo == 1 && raw.size() >= 3 &&
            static_cast<unsigned char>(raw[0]) == 0xEF &&
            static_cast<unsigned char>(raw[1]) == 0xBB &&
            static_cast<unsigned char>(raw[2]) == 0xBF) {
            raw.erase(0, 3);
        }

        const auto commentPos = raw.find(';');
        if (commentPos != std::string::npos) {
            raw = raw.substr(0, commentPos);
        }
        std::string line = trimStr(raw);
        if (line.empty()) {
            continue;
        }
        if (upperStr(line).rfind("NAME:", 0) == 0) {
            parsedName = trimStr(line.substr(5));
            continue;
        }

        // 处理行首标签 label:
        const auto colonPos = line.find(':');
        if (colonPos != std::string::npos) {
            std::string labelName = upperStr(trimStr(line.substr(0, colonPos)));
            if (labelName.empty()) {
                errorMsg = path + " 第 " + std::to_string(lineNo) + " 行标签名不能为空";
                return false;
            }
            labels[labelName] = static_cast<int>(parsedCode.size());
            line = trimStr(line.substr(colonPos + 1));
            if (line.empty()) {
                continue;
            }
        }

        auto toks = tokenizeLine(line);
        if (toks.empty()) {
            continue;
        }

        const std::string opStr = upperStr(toks[0]);
        Instruction inst;
        inst.sourceLine = lineNo;
        inst.rawText = line;

        auto failAtLine = [&](const std::string& msg) {
            errorMsg = path + " 第 " + std::to_string(lineNo) + " 行语法错误: " + msg;
            return false;
        };

        if (opStr == "MOVE") {
            inst.op = OpCode::Move;
        } else if (opStr == "FIRE") {
            inst.op = OpCode::Fire;
        } else if (opStr == "WAIT") {
            inst.op = OpCode::Wait;
        } else if (opStr == "TURN") {
            if (toks.size() != 2) {
                return failAtLine("TURN 需要 1 个方向参数 (LEFT/RIGHT/BACK)");
            }
            const std::string d = upperStr(toks[1]);
            inst.op = OpCode::Turn;
            if (d == "LEFT" || d == "L") {
                inst.imm = 0;
            } else if (d == "RIGHT" || d == "R") {
                inst.imm = 1;
            } else if (d == "BACK" || d == "B") {
                inst.imm = 2;
            } else {
                return failAtLine("未知转向参数 '" + toks[1] + "'");
            }
        } else if (opStr == "SCAN" || opStr == "AIM" || opStr == "RADAR") {
            if (toks.size() != 2 || !parseRegIndex(toks[1], inst.reg)) {
                return failAtLine(opStr + " 需要 1 个寄存器参数 (R0~R3)");
            }
            if (opStr == "SCAN") inst.op = OpCode::Scan;
            else if (opStr == "AIM") inst.op = OpCode::Aim;
            else inst.op = OpCode::Radar;
        } else if (opStr == "STAT") {
            if (toks.size() != 3 || !parseRegIndex(toks[1], inst.reg)) {
                return failAtLine("STAT 格式应为 STAT Rx, HP 或 STAT Rx, EN");
            }
            const std::string field = upperStr(toks[2]);
            if (field == "HP") {
                inst.op = OpCode::StatHp;
            } else if (field == "EN" || field == "ENERGY") {
                inst.op = OpCode::StatEn;
            } else {
                return failAtLine("未知状态字段 '" + toks[2] + "'");
            }
        } else if (opStr == "SET" || opStr == "ADD") {
            if (toks.size() != 3 || !parseRegIndex(toks[1], inst.reg) || !parseIntSafe(toks[2], inst.imm)) {
                return failAtLine(opStr + " 格式应为 " + opStr + " Rx, 整数");
            }
            inst.op = (opStr == "SET") ? OpCode::Set : OpCode::Add;
        } else if (opStr == "JMP") {
            if (toks.size() != 2) {
                return failAtLine("JMP 格式应为 JMP 标签名");
            }
            inst.op = OpCode::Jmp;
            pendingJumps.push_back({static_cast<int>(parsedCode.size()), upperStr(toks[1]), lineNo});
        } else if (opStr == "JEQ" || opStr == "JNE" || opStr == "JGT" || opStr == "JLT") {
            if (toks.size() != 4 || !parseRegIndex(toks[1], inst.reg) || !parseIntSafe(toks[2], inst.imm)) {
                return failAtLine(opStr + " 格式应为 " + opStr + " Rx, 整数, 标签名");
            }
            if (opStr == "JEQ") inst.op = OpCode::Jeq;
            else if (opStr == "JNE") inst.op = OpCode::Jne;
            else if (opStr == "JGT") inst.op = OpCode::Jgt;
            else inst.op = OpCode::Jlt;
            pendingJumps.push_back({static_cast<int>(parsedCode.size()), upperStr(toks[3]), lineNo});
        } else {
            return failAtLine("未知策略指令 '" + toks[0] + "'");
        }

        parsedCode.push_back(std::move(inst));
    }

    if (parsedCode.empty()) {
        errorMsg = "策略文件未包含任何可执行指令: " + path;
        return false;
    }

    for (const auto& pj : pendingJumps) {
        auto it = labels.find(pj.label);
        if (it == labels.end()) {
            errorMsg = path + " 第 " + std::to_string(pj.lineNo) + " 行引用了未定义标签 '" + pj.label + "'";
            return false;
        }
        parsedCode[static_cast<std::size_t>(pj.codeIndex)].targetPc = it->second;
    }

    botName_ = parsedName;
    filePath_ = path;
    code_ = std::move(parsedCode);
    return true;
}

std::string StrategyScript::instructionTextAt(int pc) const {
    if (code_.empty()) {
        return "<EMPTY>";
    }
    const int idx = ((pc % static_cast<int>(code_.size())) + static_cast<int>(code_.size())) %
                    static_cast<int>(code_.size());
    const auto& inst = code_[static_cast<std::size_t>(idx)];
    return "L" + std::to_string(inst.sourceLine) + ": " + inst.rawText;
}

bool SimulationEngine::setupMatch(const std::string& mapPath,
                                  const std::string& botAPath,
                                  const std::string& botBPath,
                                  int maxTurns,
                                  std::string& errorMsg) {
    GridMap loadedMap;
    if (!loadedMap.loadFromFile(mapPath, errorMsg)) {
        return false;
    }

    StrategyScript scriptA;
    if (!scriptA.loadFromFile(botAPath, errorMsg)) {
        return false;
    }

    StrategyScript scriptB;
    if (!scriptB.loadFromFile(botBPath, errorMsg)) {
        return false;
    }

    initialMap_ = std::move(loadedMap);
    scripts_[0] = std::move(scriptA);
    scripts_[1] = std::move(scriptB);
    maxTurns_ = std::max(5, maxTurns);
    reset();
    return true;
}

void SimulationEngine::reset() {
    history_.clear();
    cursor_ = 0;
    resultSaved_ = false;

    const auto spA = initialMap_.spawn(0);
    const auto spB = initialMap_.spawn(1);

    Robot botA(0, scripts_[0].botName(), spA.x, spA.y, spA.dir);
    botA.setScriptName(scripts_[0].filePath());

    Robot botB(1, scripts_[1].botName(), spB.x, spB.y, spB.dir);
    botB.setScriptName(scripts_[1].filePath());

    if (botA.name() == botB.name()) {
        botA.setName(botA.name() + "-1");
        botB.setName(botB.name() + "-2");
    }

    WorldSnapshot initSnap(0, initialMap_, {botA, botB});
    initSnap.turnLogs.push_back(
        "沙盒初始化就绪：地图 [" + initialMap_.mapName() + "]，" +
        botA.name() + " vs " + botB.name());
    history_.push_back(std::move(initSnap));
}

std::string SimulationEngine::stepSingleRobot(GridMap& map,
                                              Robot& self,
                                              Robot& enemy,
                                              const StrategyScript& script,
                                              std::vector<LaserCell>& beams) {
    if (!self.alive() || script.empty()) {
        return "";
    }

    const int codeSize = static_cast<int>(script.code().size());
    int pc = self.pc();
    if (pc < 0 || pc >= codeSize) {
        pc = 0;
    }

    for (int micro = 0; micro < kMaxMicroStepsPerTurn; ++micro) {
        const Instruction& inst = script.code()[static_cast<std::size_t>(pc)];
        switch (inst.op) {
            case OpCode::Scan:
                self.setReg(inst.reg, RuleJudge::scanAdjacent(map, self, enemy));
                pc = (pc + 1) % codeSize;
                break;
            case OpCode::Aim:
                self.setReg(inst.reg, RuleJudge::aimEnemyDistance(map, self, enemy));
                pc = (pc + 1) % codeSize;
                break;
            case OpCode::Radar:
                self.setReg(inst.reg, RuleJudge::radarBearing(self, enemy));
                pc = (pc + 1) % codeSize;
                break;
            case OpCode::StatHp:
                self.setReg(inst.reg, self.hp());
                pc = (pc + 1) % codeSize;
                break;
            case OpCode::StatEn:
                self.setReg(inst.reg, self.energy());
                pc = (pc + 1) % codeSize;
                break;
            case OpCode::Set:
                self.setReg(inst.reg, inst.imm);
                pc = (pc + 1) % codeSize;
                break;
            case OpCode::Add:
                self.setReg(inst.reg, self.reg(inst.reg) + inst.imm);
                pc = (pc + 1) % codeSize;
                break;
            case OpCode::Jmp:
                pc = inst.targetPc;
                break;
            case OpCode::Jeq:
                pc = (self.reg(inst.reg) == inst.imm) ? inst.targetPc : ((pc + 1) % codeSize);
                break;
            case OpCode::Jne:
                pc = (self.reg(inst.reg) != inst.imm) ? inst.targetPc : ((pc + 1) % codeSize);
                break;
            case OpCode::Jgt:
                pc = (self.reg(inst.reg) > inst.imm) ? inst.targetPc : ((pc + 1) % codeSize);
                break;
            case OpCode::Jlt:
                pc = (self.reg(inst.reg) < inst.imm) ? inst.targetPc : ((pc + 1) % codeSize);
                break;
            case OpCode::Move:
                self.setPc((pc + 1) % codeSize);
                return RuleJudge::applyMove(map, self, enemy);
            case OpCode::Turn: {
                self.setPc((pc + 1) % codeSize);
                Direction nd = self.dir();
                std::string label = "RIGHT";
                if (inst.imm == 0) {
                    nd = turnLeft(self.dir());
                    label = "LEFT";
                } else if (inst.imm == 1) {
                    nd = turnRight(self.dir());
                    label = "RIGHT";
                } else {
                    nd = turnBack(self.dir());
                    label = "BACK";
                }
                return RuleJudge::applyTurn(self, nd, label);
            }
            case OpCode::Fire:
                self.setPc((pc + 1) % codeSize);
                return RuleJudge::applyFire(map, self, enemy, beams);
            case OpCode::Wait:
                self.setPc((pc + 1) % codeSize);
                return RuleJudge::applyWait(self);
        }
    }

    // 触发单回合无动作跳转循环熔断保护
    self.setPc(pc);
    self.modifyEnergy(5);
    self.setLastAction("LOOP_GUARD(熔断蓄能)");
    return "[" + std::string(1, self.tag()) + ":" + self.name() +
           "] 连续条件跳转达上限，自动熔断保护并蓄能 +5 EN";
}

bool SimulationEngine::stepForward() {
    if (history_.empty()) {
        return false;
    }

    // 若当前处于历史回放位置，前进即切到下一帧已录制快照
    if (cursor_ < latestTurn()) {
        ++cursor_;
        return true;
    }

    const WorldSnapshot& prev = history_.back();
    if (prev.matchOver) {
        return false;
    }

    WorldSnapshot next(prev.turn + 1, prev.map, prev.bots);

    // 奇偶回合交替先手，保证回合制对抗公平性
    const int firstIdx = (next.turn % 2 == 1) ? 0 : 1;
    const int secondIdx = 1 - firstIdx;

    if (next.bots[static_cast<std::size_t>(firstIdx)].alive()) {
        std::string log1 = stepSingleRobot(
            next.map,
            next.bots[static_cast<std::size_t>(firstIdx)],
            next.bots[static_cast<std::size_t>(secondIdx)],
            scripts_[static_cast<std::size_t>(firstIdx)],
            next.laserBeams);
        if (!log1.empty()) {
            next.turnLogs.push_back(log1);
        }
    }

    if (next.bots[static_cast<std::size_t>(secondIdx)].alive()) {
        std::string log2 = stepSingleRobot(
            next.map,
            next.bots[static_cast<std::size_t>(secondIdx)],
            next.bots[static_cast<std::size_t>(firstIdx)],
            scripts_[static_cast<std::size_t>(secondIdx)],
            next.laserBeams);
        if (!log2.empty()) {
            next.turnLogs.push_back(log2);
        }
    }

    std::string winner;
    std::string reason;
    if (RuleJudge::checkMatchOver(next.bots, next.turn, maxTurns_, winner, reason)) {
        next.matchOver = true;
        next.winner = winner;
        next.overReason = reason;
        next.turnLogs.push_back(">>> 对局结束！胜方: " + winner + "（" + reason + "）");
    }

    history_.push_back(std::move(next));
    cursor_ = latestTurn();
    return true;
}

int SimulationEngine::stepForwardMany(int steps) {
    int moved = 0;
    for (int i = 0; i < steps; ++i) {
        if (!stepForward()) {
            break;
        }
        ++moved;
    }
    return moved;
}

int SimulationEngine::stepBackward(int steps) {
    if (steps <= 0 || cursor_ == 0) {
        return 0;
    }
    const int oldCursor = cursor_;
    cursor_ = std::max(0, cursor_ - steps);
    return oldCursor - cursor_;
}

bool SimulationEngine::seekTurn(int targetTurn) {
    if (targetTurn < 0 || targetTurn > latestTurn()) {
        return false;
    }
    cursor_ = targetTurn;
    return true;
}

std::vector<std::string> SimulationEngine::diffWithPrevious() const {
    std::vector<std::string> diffs;
    if (cursor_ <= 0) {
        diffs.push_back("当前为第 0 回合初始快照，无更早状态可对比。");
        return diffs;
    }

    const WorldSnapshot& prev = history_[static_cast<std::size_t>(cursor_ - 1)];
    const WorldSnapshot& curr = history_[static_cast<std::size_t>(cursor_)];

    for (std::size_t i = 0; i < 2; ++i) {
        const Robot& b0 = prev.bots[i];
        const Robot& b1 = curr.bots[i];
        std::ostringstream oss;
        oss << "[" << b1.tag() << ":" << b1.name() << "] ";
        bool changed = false;

        if (b0.x() != b1.x() || b0.y() != b1.y()) {
            oss << "位置(" << b0.x() << "," << b0.y() << ")->(" << b1.x() << "," << b1.y() << ")  ";
            changed = true;
        }
        if (b0.dir() != b1.dir()) {
            oss << "朝向 " << directionArrow(b0.dir()) << "->" << directionArrow(b1.dir()) << "  ";
            changed = true;
        }
        if (b0.hp() != b1.hp()) {
            oss << "HP " << b0.hp() << "->" << b1.hp() << "  ";
            changed = true;
        }
        if (b0.energy() != b1.energy()) {
            oss << "EN " << b0.energy() << "->" << b1.energy() << "  ";
            changed = true;
        }
        if (b0.score() != b1.score()) {
            oss << "得分 " << b0.score() << "->" << b1.score() << "  ";
            changed = true;
        }
        if (b0.pc() != b1.pc()) {
            oss << "PC " << b0.pc() << "->" << b1.pc();
            changed = true;
        }
        if (!changed) {
            oss << "无关键字段变化";
        }
        diffs.push_back(oss.str());
    }

    const int prevBat = prev.map.countActiveKind(EntityKind::Battery);
    const int currBat = curr.map.countActiveKind(EntityKind::Battery);
    const int prevTrap = prev.map.countActiveKind(EntityKind::Trap);
    const int currTrap = curr.map.countActiveKind(EntityKind::Trap);
    if (prevBat != currBat || prevTrap != currTrap) {
        std::ostringstream mapDiff;
        mapDiff << "[场景道具] 剩余能量块 " << prevBat << "->" << currBat
                << "，剩余陷阱 " << prevTrap << "->" << currTrap;
        diffs.push_back(mapDiff.str());
    }
    return diffs;
}

MatchRecord SimulationEngine::buildMatchRecord() const {
    const WorldSnapshot& snap = history_.back();
    MatchRecord rec;
    rec.timestamp = RecordManager::currentTimestamp();
    rec.mapName = snap.map.mapName();
    rec.botA = snap.bots[0].name();
    rec.botB = snap.bots[1].name();
    rec.scoreA = snap.bots[0].score();
    rec.scoreB = snap.bots[1].score();
    rec.hpA = snap.bots[0].hp();
    rec.hpB = snap.bots[1].hp();
    rec.turns = snap.turn;
    rec.winner = snap.matchOver ? snap.winner : "未完赛";
    return rec;
}

} // namespace gridbot
