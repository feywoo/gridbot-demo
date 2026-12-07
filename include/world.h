#pragma once

#include <array>
#include <memory>
#include <string>
#include <vector>

namespace gridbot {

// 四向朝向定义
enum class Direction {
    Up = 0,
    Right = 1,
    Down = 2,
    Left = 3
};

// 实体类别（用于雷达扫描与碰撞结算）
enum class EntityKind {
    Empty = 0,
    Wall = 1,
    Battery = 2,
    Trap = 3,
    Robot = 4
};

// 方向工具函数
Direction turnLeft(Direction dir);
Direction turnRight(Direction dir);
Direction turnBack(Direction dir);
void directionDelta(Direction dir, int& dx, int& dy);
std::string directionName(Direction dir);
std::string directionArrow(Direction dir);

// ============================================================
// 模块一（成员 A）：地图与实体多态体系
// Entity 抽象基类 —— 统一管理二维网格上的地形、道具与机器人
// ============================================================
class Entity {
protected:
    int x_ = 0;
    int y_ = 0;
    bool active_ = true;

public:
    Entity(int x, int y) : x_(x), y_(y) {}
    virtual ~Entity() = default;

    int x() const { return x_; }
    int y() const { return y_; }
    void setPosition(int nx, int ny) { x_ = nx; y_ = ny; }

    bool active() const { return active_; }
    void deactivate() { active_ = false; }

    // 纯虚多态接口：类别、双字符终端渲染符号、是否可通行、是否阻挡激光、深拷贝快照
    virtual EntityKind kind() const = 0;
    virtual std::string glyph() const = 0;
    virtual std::string typeName() const = 0;
    virtual bool isPassable() const = 0;
    virtual bool blocksLaser() const = 0;
    virtual std::unique_ptr<Entity> clone() const = 0;
};

// 墙体实体：不可通行，阻挡激光与视线
class WallEntity : public Entity {
public:
    WallEntity(int x, int y) : Entity(x, y) {}
    EntityKind kind() const override { return EntityKind::Wall; }
    std::string glyph() const override { return "##"; }
    std::string typeName() const override { return "墙体"; }
    bool isPassable() const override { return false; }
    bool blocksLaser() const override { return true; }
    std::unique_ptr<Entity> clone() const override {
        return std::make_unique<WallEntity>(*this);
    }
};

// 能量块实体：可拾取，恢复机器人能量并增加积分
class BatteryEntity : public Entity {
    int energyBonus_ = 20;
    int scoreBonus_ = 15;

public:
    BatteryEntity(int x, int y, int energyBonus = 20, int scoreBonus = 15)
        : Entity(x, y), energyBonus_(energyBonus), scoreBonus_(scoreBonus) {}

    int energyBonus() const { return energyBonus_; }
    int scoreBonus() const { return scoreBonus_; }

    EntityKind kind() const override { return EntityKind::Battery; }
    std::string glyph() const override { return "++"; }
    std::string typeName() const override { return "能量块"; }
    bool isPassable() const override { return true; }
    bool blocksLaser() const override { return false; }
    std::unique_ptr<Entity> clone() const override {
        return std::make_unique<BatteryEntity>(*this);
    }
};

// 陷阱实体：踩中触发扣血并失效
class TrapEntity : public Entity {
    int damage_ = 15;

public:
    TrapEntity(int x, int y, int damage = 15) : Entity(x, y), damage_(damage) {}

    int damage() const { return damage_; }

    EntityKind kind() const override { return EntityKind::Trap; }
    std::string glyph() const override { return "^^"; }
    std::string typeName() const override { return "脉冲陷阱"; }
    bool isPassable() const override { return true; }
    bool blocksLaser() const override { return false; }
    std::unique_ptr<Entity> clone() const override {
        return std::make_unique<TrapEntity>(*this);
    }
};

// 机器人实体：继承自 Entity，拥有生命、能量、得分与策略运行上下文
class Robot : public Entity {
public:
    static constexpr int kMaxHp = 100;
    static constexpr int kMaxEnergy = 100;

private:
    int id_ = 0;                       // 0 -> Alpha (A), 1 -> Beta (B)
    std::string name_;                 // 机器人显示名称
    std::string scriptName_;           // 绑定的策略文件名
    Direction dir_ = Direction::Right; // 当前朝向
    int hp_ = kMaxHp;
    int energy_ = 60;
    int score_ = 0;
    int pc_ = 0;                       // 当前策略指令指针
    std::array<int, 4> regs_{0, 0, 0, 0}; // 传感与策略状态寄存器 R0~R3
    std::string lastAction_ = "READY";

public:
    Robot(int id, std::string name, int x, int y, Direction dir);

    int id() const { return id_; }
    char tag() const { return id_ == 0 ? 'A' : 'B'; }
    const std::string& name() const { return name_; }
    void setName(const std::string& name) { name_ = name; }

    const std::string& scriptName() const { return scriptName_; }
    void setScriptName(const std::string& s) { scriptName_ = s; }

    Direction dir() const { return dir_; }
    void setDir(Direction d) { dir_ = d; }

    int hp() const { return hp_; }
    int energy() const { return energy_; }
    int score() const { return score_; }
    bool alive() const { return hp_ > 0; }

    void modifyHp(int delta);
    void modifyEnergy(int delta);
    void addScore(int delta) { score_ += delta; }

    int pc() const { return pc_; }
    void setPc(int nextPc) { pc_ = nextPc; }

    int reg(int idx) const { return regs_.at(static_cast<std::size_t>(idx)); }
    void setReg(int idx, int val) { regs_.at(static_cast<std::size_t>(idx)) = val; }
    const std::array<int, 4>& regs() const { return regs_; }

    const std::string& lastAction() const { return lastAction_; }
    void setLastAction(const std::string& act) { lastAction_ = act; }

    EntityKind kind() const override { return EntityKind::Robot; }
    std::string glyph() const override;
    std::string typeName() const override { return "机器人"; }
    bool isPassable() const override { return false; }
    bool blocksLaser() const override { return true; }
    std::unique_ptr<Entity> clone() const override {
        return std::make_unique<Robot>(*this);
    }
};

// 二维网格地图数据与外部 .map 文件加载器
struct SpawnPoint {
    int x = 1;
    int y = 1;
    Direction dir = Direction::Right;
};

class GridMap {
private:
    std::string mapName_ = "Default Arena";
    std::string sourcePath_;
    int width_ = 0;
    int height_ = 0;
    std::vector<std::unique_ptr<Entity>> items_; // 地形与道具实体（多态容器）
    std::array<SpawnPoint, 2> spawns_;

public:
    GridMap() = default;
    GridMap(const GridMap& other);
    GridMap& operator=(const GridMap& other);
    GridMap(GridMap&&) noexcept = default;
    GridMap& operator=(GridMap&&) noexcept = default;

    // 从 .map 配置文件加载并校验地图
    bool loadFromFile(const std::string& filePath, std::string& errorMsg);

    const std::string& mapName() const { return mapName_; }
    const std::string& sourcePath() const { return sourcePath_; }
    int width() const { return width_; }
    int height() const { return height_; }
    bool inBounds(int x, int y) const;

    const SpawnPoint& spawn(int botId) const {
        return spawns_.at(static_cast<std::size_t>(botId));
    }

    // 查询指定格子的有效地形/道具实体（不含机器人）
    Entity* itemAt(int x, int y);
    const Entity* itemAt(int x, int y) const;

    const std::vector<std::unique_ptr<Entity>>& items() const { return items_; }
    int countActiveKind(EntityKind kind) const;
};

} // namespace gridbot
