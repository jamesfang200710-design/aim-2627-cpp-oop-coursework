# 设计与调试记录

## 1. 命名空间与类职责

四个命名空间按「领域 → 调度 → 审计 → 应用」单向分层，箭头表示允许的依赖方向：

| 命名空间 | 核心类型 | 职责 | 允许依赖 |
| --- | --- | --- | --- |
| `warehouse` | `Order`、`PickStation`、`Inventory` | 订单与拣货站的数据结构与状态：注册站点、按 ID 查询、筛选候选、原子扣减并置 `busy`、完成任务 | 仅 C++ 标准库 |
| `dispatch` | `DispatchPolicy`、`PriorityPolicy`、`StockPolicy`、`Scheduler` | 策略抽象与选择规则；串联「校验 → 筛候选 → 选站 → 原子扣减 → 记轨迹」 | `warehouse`、`audit` |
| `audit` | `Trace`、`TraceEvent` | 按发生顺序追加成功事件，不校验订单、不调用调度器 | 仅 C++ 标准库 |
| `app` | `normalize_sku`、`valid_station_id`、`valid_order_id` | 输入规范化与 ID 合法性校验，隔离输入清洗与业务规则 | `app/cli.hpp` 自身 |

依赖是单向的：`warehouse/domain.hpp` 只包含 `<map>`、`<optional>`、`<string>`、`<vector>`，
不含任何 `dispatch/` 头文件或 ROS 头文件；`dispatch` 依赖 `warehouse` 与 `audit`；`audit`
不反向依赖 `dispatch`；ROS 节点只通过 `dispatch::Scheduler` 与 `warehouse::Inventory` 的
公开接口调用核心库。头文件都带完整 include guard，且没有任何 `using namespace`。

## 2. 策略差异对比

两种策略都实现 `dispatch::DispatchPolicy`，`Scheduler` 只持有基类指针，切换策略不需要改
`Scheduler` 代码。输入统一是「按站点 ID 字典序升序排好的合格候选列表」：

| 策略 | 选择规则 |
| --- | --- |
| `priority` | 直接选候选列表第一个，即站点 ID 字典序最小的合格候选 |
| `stock` | 选当前库存最多的候选；库存并列时选站点 ID 字典序较小者 |

同一初始状态、同一订单选出不同站点的具体示例（已实际运行验证）：

```
初始：S1 stock=2 idle，S2 stock=5 idle
订单：ORDER O1 SKU-A 2（两台都合格）

policy=priority → O1 分到 S1
policy=stock    → O1 分到 S2
```

因为 `stock` 先比库存（5 > 2），`priority` 只认字典序（S1 < S2）。若两台库存都是 2，
`stock` 也会退回到较小编号 S1，与 `priority` 一致。

## 3. 状态转换表

以 `S1` 为例，「当前订单」为空表示未持有订单；库存只在派单成功时减少，完成后不恢复。

| 操作情形 | 库存变化 | 机器人状态 | 当前订单 ID | Trace 变化 |
| --- | --- | --- | --- | --- |
| 派单成功 | 选中站点库存 − 订单数量（结果 ≥ 0） | `idle` → `busy` | 记录该订单 ID | 追加 `DISPATCH <订单> <站点>` |
| 派单失败（数量非法 / 无候选 / 库存不足） | 所有站点不变 | 不变 | 不变 | 不追加 |
| 完成成功 | 不变（货物已拣出，不恢复） | `busy` → `idle` | 清空 | 追加 `COMPLETE <订单> <站点>` |
| 重复完成 | 不变 | 不变 | 不变 | 不追加 |
| 错误完成（站点不符 / 订单不符 / 站点空闲 / 站点不存在） | 不变 | 不变 | 不变 | 不追加 |

## 4. Q4 调试证据

**复现输入**（`src/debug/main.cpp` 的 `main`，保持模板原样）：
初始 `S1=3`、`S2=5`，两台均 idle；依次 `submit("O1", 2)`、`submit("O2", 6)`、
`complete(S1)`、`submit("O3", 1)`。

**错误输出**（模板原始实现）：

```
S1 no -1 yes 0
```

第 3 个字段 `-1` 就是缺陷：处理被拒绝的 O2 之后 S2 的库存变成 −1。

**根因分析**：旧实现的 `LegacyDispatcher::submit` 先把候选站点的库存扣掉，再检查扣减
结果是否为负：

```cpp
item.second -= quantity;          // 先扣
if (item.second < 0) {            // 后查
    return {false, "", "insufficient stock"};
}
```

拒绝路径没有回滚，于是「失败的派单」留下了副作用——库存被扣成负数，违反「失败派单必须
严格无副作用」的事务一致性要求。同一个循环里，`busy` 站点虽然在 `if (!busy_[...])` 中
被跳过，但库存检查的先后顺序错误掩盖了这一点：只要第一个空闲站点库存不足就直接返回，
不再扫描后续站点，也不会污染它们的状态；真正的问题只出在「已扣减但未提交」上。

**修复逻辑**（只调整校验与修改的先后顺序，类结构、公开方法、输出格式都不变）：

```cpp
if (order_id.empty() || quantity <= 0) {
    return {false, "", "invalid order"};     // 先校验订单合法性
}
for (auto& item : stock_) {
    const std::string& station_id = item.first;
    if (busy_[station_id]) {
        continue;                            // 跳过忙碌站点，继续扫描
    }
    if (item.second < quantity) {
        return {false, "", "insufficient stock"};  // 先判库存，不扣减
    }
    item.second -= quantity;                 // 全部校验通过后才扣减
    busy_[station_id] = true;
    orders_[station_id] = order_id;
    return {true, station_id, "accepted"};
}
return {false, "", "no available station"};
```

**修复后输出**：

```
S1 no 5 yes 0
```

S2 保持 5；`complete(S1)` 让 S1 回到 idle、库存保持 1；O3 需求 1 恰好满足，S1 变为 0。

## 5. 修复前输出记录

- 原始版本（模板 commit `9ca9389`，未修复）：`S1 no -1 yes 0`
- 修复后（当前版本）：`S1 no 5 yes 0`
- 复现命令：`./build/debug_task`

修复前的那次运行记录保留在本节；历史提交已被合并整理，因此不依赖 Git 历史还原。

## 6. 边界验证记录

以下用例都用仓库内的核心库实际运行得到（`policy=priority` 除非另注），格式为
输入 → 预期 → 实际。

**（1）库存不足**

- 输入：`S1 stock=1`，`submit({O1, SKU-A, 2})`
- 预期：拒绝；库存仍为 1；不产生 Trace
- 实际：`accepted=false station="" stock=1 trace=0` ✅

**（2）库存恰好等于订单数量**

- 输入：`S1 stock=2`，`submit({O1, SKU-A, 2})`
- 预期：接受；库存变 0；机器人变 busy；Trace 追加一条 `DISPATCH O1 S1`
- 实际：`accepted=true station=S1 stock=0 busy=yes trace=1` ✅

**（3）忙碌站点被跳过**

- 输入：`S1 stock=3`、`S2 stock=3`；先 `submit({O1, SKU-A, 1})`（分到 S1），再
  `submit({O2, SKU-A, 1})`
- 预期：O2 分到 S2；S1 库存 2、S2 库存 2；Trace 两条
- 实际：`station=S2 stockS1=2 stockS2=2 trace=2` ✅

**（4）重复完成同一订单**

- 输入：`S1 stock=3`；`submit({O1, SKU-A, 1})` 后连续两次 `complete(S1, O1)`
- 预期：第一次成功，第二次失败；库存保持 2；Trace 只有 `DISPATCH O1 S1` 与
  `COMPLETE O1 S1` 两条
- 实际：`first=true again=false stock=2 trace=2` ✅

**（5）重复注册同一站点**

- 输入：`add_station("S1", 1)` 后再次 `add_station("S1", 5)`
- 预期：抛 `std::invalid_argument`，原库存与状态不被覆盖
- 实际：`invalid_argument, stock=1` ✅

**（6）完整事件序列与 Trace 契约**

- 输入：`S1=3`、`S2=2`；`ORDER O1 SKU-A 1`、`ORDER O2 SKU-A 1`、`ORDER O3 SKU-A 2`、
  `COMPLETE O1`、`ORDER O4 SKU-A 3`
- 预期：O1→S1、O2→S2、O3 拒绝、O1 完成、O4 拒绝；Trace 恰为 3 条成功事件
- 实际：Trace = `DISPATCH O1 S1`、`DISPATCH O2 S2`、`COMPLETE O1 S1`；终态
  `S1 stock=2 idle`、`S2 stock=1 busy O2` ✅
