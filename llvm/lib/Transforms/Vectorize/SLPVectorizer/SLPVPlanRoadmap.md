# Extending SLP vectorization via VPlan

Review of the structure of the -slp-use-vplan path (branch `slp-vplan`, 27e40667118f) for extending it incrementally to all of legacy SLP.

**Design question:** how do values computed by the plan reach IR users other than a store, and where does each recipe get emitted? Adding new node kinds only needs new transforms. Covering anything beyond store roots means changing these two things, and nothing in the branch models either of them yet.

All references are at the tip of `slp-vplan`. `SLPVPlan.cpp` means `llvm/lib/Transforms/Vectorize/SLPVectorizer/SLPVPlan.cpp`.

## 1. Verdict

Yes, it extends incrementally along the node-kind axis, with one exception: the hard rework is on the root-kind and placement axes.
- **Node kinds:** casts, cmp/select, intrinsics, splats, operand reordering, other memory forms and reuse all plug into two existing points: `canImport` (SLPVPlan.cpp:233) and the `widenOperands` dispatch (SLPVPlan.cpp:403-405).
- **Cost paths need no loop-vectorizer state.** The cost code for casts, cmp/select (VPlanRecipes.cpp:1347-1491), intrinsics (2616) and `VPReductionRecipe` (3825-3866) calls only TTI. None of them needs CM or PSE.
- **DAG sharing works without a map.** `importOperands` replaces all uses of the live-in (SLPVPlan.cpp:255-261), so gathers from earlier levels become BuildVectors of extracts that `foldExtracts` can fold.
- **Exception: only stores carry results out.** Stores are the only way a plan value leaves the plan. `canImport` requires every IR user to be in `Replaced` (239-241), and the driver erases everything in `Replaced` (SLPVectorizer.cpp:31946).
- **Exception: one emission point.** Everything is emitted at one point, the last root (SLPVPlan.cpp:442), and memory legality is decided against that point at import (`canExecuteAt`, 150-185).

Every root kind except stores, plus external uses, scheduling, PHIs and cross-block trees, needs one or both of these changed. Of these, only placement is a real rework: it moves part of the legality out of import.

## 2. Blockers, by severity

**B1. No live-outs: a plan value cannot replace an IR value that has users.**
- **Where:** SLPVPlan.cpp:239-241 (`canImport`: every user replaced), 199-206 (`Replaced` used as the erase list), 438-449 (`execute` drops its `VPTransformState`), SLPVectorizer.cpp:31946.
- **Assumption:** every replaced scalar is dead after execution.
- **Blocks:** external uses, insertelement roots, reductions (the reduced scalar), `tryToVectorizeList` roots, PHIs, and keeping scalars alive.
- **Smallest change:** route IR users through the extracts `extractRemainingUses` already creates.
  - `BundlePlan` records `(Instruction *, VPValue *)` live-outs.
  - `execute()` replaces all uses from `State.get` before returning, so the driver's erase contract is unchanged.
  - `canImport` admits instructions whose remaining users come after InsertPt, for dominance.
  - About 50 lines.
- **VPlan-native alternative:** let `VPIRInstruction` take operands for the external user, as `VPIRPhi` does for exit values. Today `VPIRInstruction::execute` asserts it has no operands (VPlanRecipes.cpp:2149). This is closer to the loop vectorizer's model but touches more VPlan code. That is your call.
- **When:** next, as its own feature commit. Its test effect already exists in `stores-outside-users.ll`, `@add_outside_user` and `@load_outside_user`.

**B2. Single emission point at the last root.**
- **Where:**
  - header comment SLPVPlan.cpp:18-21;
  - `canExecuteAt` hard-wired to InsertPt (150-185) and used by `canImport` (243);
  - three `VPBuilder(Plan->getEntry()->begin())` sites (257, 290, 314);
  - same-block rule (237).
- **Evidence:** in `@loads_aliasing_store_between` the shared CHECK puts `load <4 x i32>` above `store i32 7, ptr %r`. The plan cannot emit that, so this case is vectorized by the legacy fallback. Replacing legacy for store roots therefore regresses it.
- **Blocks:** loads that have to stay above a may-alias write, external users between the roots, cross-block operands, PHIs, and scheduling.
- **Existing mechanism:** `VPIRInstruction::execute` moves the insert point after its IR instruction (VPlanRecipes.cpp:2148-2154). Plans without a loop just run `executeRecipes` (VPlan.cpp:930), so IR anchors inside the single block already give per-recipe positions. `VPIRBasicBlock` covers multiple blocks.
- **The actual rework:** operand memory legality moves from import (`canImport` → `canExecuteAt(InsertPt)`) to a placement pass. The "IR legality only in import" invariant then holds only partly.
- **Smallest change now:**
  - one helper for where a new operand recipe goes, replacing the three entry-begin sites;
  - `canExecuteAt` takes the target position as a parameter.
  - Until placement exists, add no position-dependent import rules outside `canExecuteAt`.

**B3. `createBuildVector` applies a memory-layout predicate to every BuildVector.**
- **Where:** SLPVPlan.cpp:62-72, plus the assert at 324.
- **The mismatch:** `hasIrregularType` asks whether an array of N elements is bitcast-compatible with `<N x Ty>` (VectorTypeUtils.h:113-117). That is a store/load question, but it is applied to register BuildVectors too.
- **Why the assert holds today:** a binop's operands have its result type, which the store BuildVector already passed.
- **What breaks:** the first operation whose operand type differs, such as `zext i1`, `select` with an i1 condition, or `icmp` feeding a select. `createBuildVector` returns nullptr and the assert fires.
- **Fix:** move the irregular-type check to the consecutive-memory transforms (`widenStores`, and `widenLoads` or `areConsecutive`). Keep only the vector-type rejection in `createBuildVector` until revectorization.
- **When:** before or with the casts commit. It is about 5 moved lines plus a `zext(load i1)` or `select(icmp)` test.

**B4. `widenBinOps` is the general widening step under a binop-only name, and `canImport`'s opcode list duplicates it.**
- **Where:** SLPVPlan.cpp:302-337 and 235.
- **Problem:** with your "extend, don't rename" rule, casts, cmp/select, fneg/freeze and intrinsics would each copy lines 302-337, or force a later rename.
- **Why little changes:** `VPWidenRecipe` already handles binops, cmp, select, freeze and fneg (VPlanRecipes.cpp:3182-3215). Only casts need `VPWidenCastRecipe`.
- **Change:** in b8c7b6b041bc, name the step for same-opcode lanes. Isolate two pieces: the lane-compatibility check (opcode, later predicate, source type, intrinsic ID) and the recipe construction (one switch).
- **Reuse:** LV's `VPRecipeBuilder::tryToWiden` (LoopVectorize.cpp:5819) has the same switch but depends on `CM.isPredicatedInst`, so it can't be reused as is.
- **When:** fold into b8c7b6b041bc before the next feature commit.

**B5. VF equals the number of roots, and roots import other roots as live-ins.**
- **Where:** SLPVPlan.cpp:144, 123-132, 187-197, 212.
- **Blocks:**
  - reductions: VF is the number of reduced values and the roots are the reduction ops;
  - insertelement chains: each root's vector operand is the previous root, so the "single def per IR value" invariant at 255-256 breaks.
- **Fix:**
  - after importing, replace each root's live-in with its scalar (as at 259-261);
  - the sink transform sets VF instead of the constructor;
  - `widenStores` takes the root scalars instead of scanning the whole entry block.
- **When:** with the second root kind. It is tiny.

**B6. `ScalarCost` and `Replaced` are flat, with no record per widened recipe.**
- **Where:** SLPVPlan.cpp:60-66, 199-206.
- **Blocks:** cost-based un-widening of a subtree, and keeping a scalar alive instead of extracting it.
- **Fix when needed:** a map from widened recipe to the lanes it replaced, with `getCost` deriving `ScalarCost` from it. Not before.

**B7. `unimportScalars` treats any VPInstruction with an underlying value as an imported scalar, and `foldExtracts` runs once with a single width.**
- **Where:** SLPVPlan.cpp:265-276; 413-414 and 364.
- **Problem:** once IR `extractelement`s are importable (reusing earlier vectorized values), they are un-imported at the end of each level, before `foldExtracts` sees them. Their source vector may also have a different width.
- **Fix in that commit:** run `foldExtracts` inside `widenOperands` before `unimportScalars`, and add a width check. Low.

**B8. Import is all-or-nothing per BuildVector (SLPVPlan.cpp:246-254, doc at 101-102).**
- **Why it can go:** `unimportScalars` already sweeps every level, so the check is only a compile-time shortcut.
- **Blocks:** copyable/identity lanes (`add x, 0`), where legacy vectorizes and the plan gathers, and partial widening.
- **Change:** drop it when copyable elements land. The compile-time effect is unverified.

**VPlan-core precursors** (not SLPVPlan rework):
- **No shuffle VPInstruction.** VPlan.h has only `ConcatVectors`, `Broadcast`, `BuildVector` and `Reverse` (1327, 1352, 1355, 1401). Needed for alternate opcodes, permuted reuse and gathers from several sources.
- **`truncateToMinimalBitwidths` assumes a loop region.** It walks `getVectorPreheader()` and the loop region (VPlanTransforms.cpp:2645). It is keyed by the underlying instruction, which the opcode constructor of `VPWidenRecipe` never sets (VPlan.h:1830).
- **Plans without a loop are single-block only** (VPlan.cpp:930).
- **Revectorization needs vector element types across all recipes.**

**Driver (low):** the hook at SLPVectorizer.cpp:31939-31949 is fine for coexistence. Replacing legacy per root kind will need the plan to produce the slicing signals legacy supplies today: `TreeSize` and `nullopt` for non-schedulable slices (around 32661-32690).

## 3. Incremental roadmap

`[P]` marks steps that need a precursor first.

| # | Step | Extension point | Missing today | Size |
|---|---|---|---|---|
| 0 | [P] B3 and B4, folded into 8c69b514/b8c7b6b0 | `createBuildVector`, widen step | — | ~0 net |
| 1 | Casts | B4 switch → `VPWidenCastRecipe`; `canImport` | same-source-type check | ~25 |
| 2 | Cmp/select/fneg/freeze | B4 switch → `VPWidenRecipe` | predicate equality; i1 BuildVectors (B3) | ~20 |
| 3 | Splats | new plan pass: BuildVector of one value → `Broadcast` | — | ~15; `@adds` changes |
| 4 | Commutative operand reordering | new `runPass` between `importOperands` and `widenOperands`; siblings via the BuildVector's single user | look-ahead scoring on plan values | 60-100; `@adds_of_swapped_loads` and `_swapped_operands` already exist |
| 5 | [P B1] External uses | `extractRemainingUses` + live-outs | live-out mechanism | ~50; tests exist |
| 6 | Reversed, gathered, masked and strided loads | `widenLoads` | `Reverse`; non-consecutive `VPWidenLoadRecipe` (cost at VPlanRecipes.cpp:4636); `VPWidenMemIntrinsicRecipe` | 30-60 each |
| 7 | Intrinsics, then vector-library calls | B4 switch → `VPWidenIntrinsicRecipe` / `VPWidenCallRecipe` | call import rule via `canExecuteAt`; VFDatabase lookup | ~40 |
| 8 | [P shuffle] Permuted reuse; alternate opcodes | BuildVector-of-extracts fold; widen step | shuffle VPInstruction in VPlan core | 80 core + 40 |
| 9 | [P B1, B5] Insertelement / buildvector roots | sink transform plus a dispatch in `create`; shared driver helper | live-out of the final insert | ~80 |
| 10 | [P B1, B5] Horizontal reductions, one chunk | sink → `VPReductionRecipe`; hook in `vectorizeHorReduction` | VF from the sink; reuse legacy's reduction matching as root import | 100-150 |
| 11 | [P B1] List roots (`tryToVectorizeList`) | identity sink plus live-outs | — | ~40 |
| 12 | Several trees per block | import IR `extractelement`; `foldExtracts` (B7) | width check | ~30 |
| 13 | [P core] Min-bitwidth | new pass after the loop | `truncateToMinimalBitwidths` for plans without a loop and without underlying values; MinBWs computed at import | 60+ |
| 14 | [P B2] Placement/scheduling | `VPIRInstruction` anchors; `canExecuteAt(Pos)` | operand legality moves to placement | 200+ |
| 15 | [P multi-block] PHIs, cross-block trees | `VPIRBasicBlock`s in plans without a loop; `VPWidenPHIRecipe` | multi-block execute | large |
| 16 | [P core] Revectorization | `createBuildVector` vector-type rejection | vector element types in recipes | large, VPlan-wide |
| 17 | Retire legacy for stores, then per root kind | driver | 1-8 and 14 (otherwise `@loads_aliasing_store_between` regresses); plan-supplied slicing signals | — |

## 4. Already general, leave as is

- **Root and operand import** (`importScalar`, SLPVPlan.cpp:121-132): VPlan0-style for any opcode.
- **Live-in identity as the single def** (255-261) and extracts on demand (339-350). They already serve DAGs and repeated lanes, and will serve external uses.
- **BuildVector as gather**, with its cost and constant-lane folding (VPlanRecipes.cpp BuildVector cases), and `foldExtracts` (apart from B7).
- **`areConsecutive` / `getConstantDifference`** (74-119): constant difference by SCEV, reusable for strided and reversed accesses.
- **Scalar cost at VF 1** from plan recipes and the single cost comparison: valid across opcodes, since the needed cost paths call only TTI.
- **`canExecuteAt`** as the one alias-query function for roots and operands, with one `BatchAA` per plan. Only its anchor needs to become a parameter.
- **The `create()` level loop** with one `runPass` per step: a new step is one call.
- **Falling back to legacy** on nullptr or false.
- **VPlan core commits:** plans without a loop and `VPlan::F`, the optional loop-vectorizer parts of `VPCostContext`, the SE-only `getSCEVExprForVPValue`, the `VPBuilder.h` move, and the "VPlan for block in" header. None needs changing.
