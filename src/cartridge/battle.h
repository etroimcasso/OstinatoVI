// The graphics program's side of a battle the cartridge's battle program runs on a machine: every graphics call
// the battle makes answered as the graphics program answers it, and the frames it spends run as its interrupt and
// its frame waits run them.
//
//     cartridge::Battle battle{machine, cells, stack, hooks, danceKeptRun};
//     battle.useMonsterSprites(sprites);
//     battle.begin(frames);                       // a cartridge::FrameSource, which outlives the run
//     // ... the battle run on the field's stack (cartridge/frame/field_stack.h), each graphics call handed on:
//     battle.answer(call);
//     if (!battle.runTheCommandsRoutine(call)) { /* the menu queue's position, which has no answer */ }
//     // ...
//     battle.end();
//
// The answer lays what the graphics program writes for the battle program and runs the graphics program's own
// routines where it runs them: at the opening the scene set up, the party's sheets loaded and looks opened, then
// the opening's frames; at the loop's frame wait the interrupt's byte below the records and the frame, its look
// refresh and clock run on the loop's frame; at a wrap-up's frame wait the same frame on the battle's; a menu the
// clock opens on the loop's frame leaving the menu queue update's returns; a script's frames, with the rows it walks,
// the background a dance changes, a formation change's and the final battle's next stage's lays, and its tail; the
// celebration's frames; the final battle's scroll stopping the party's running and battle time. What it writes goes
// through a CellWriter; what it reads comes from the cells as they stand.
//
// The run's owner hears of the loop's frame wait, each script read and the clock's runs through BattleHooks.
#pragma once

#include <cstdint>
#include <optional>
#include <span>
#include <vector>

#include "data/battle_gfx_tables.h"
#include "data/monster_sprites.h"

#include "cartridge/calls.h"
#include "cartridge/cell_writer.h"
#include "cartridge/course.h"
#include "cartridge/frame/field_stack.h"
#include "cartridge/frame/interrupt_frame.h"
#include "cartridge/frame_source.h"
#include "cartridge/lay/first_step.h"
#include "cartridge/machine.h"
#include "cartridge/read/script.h"

namespace ostinato::cartridge {

// What a battle's answer hands its run's owner. Each is called from inside a graphics call's answer.
class BattleHooks {
public:
    virtual ~BattleHooks() = default;

    // The loop's frame wait (BattleLoop's graphics command $01, battle_main.asm:72-73) is being answered, before
    // anything of its frame is laid or run.
    virtual void atTheLoopsFrameWait(const GraphicsCall& call) = 0;
    // The loop's frame wait's frame has run: its look refresh and its clock.
    virtual void afterTheLoopsFrame() = 0;
    // A script the battle asked to play ($04), read as the graphics program reads it as it starts to play.
    virtual void scriptRead(const std::vector<ScriptCommandRead>& script) = 0;
    // The battle program's clock is about to run inside an answer (`running` true), or has returned (false): its
    // reads and writes are the battle program's, not the answer's.
    virtual void clockRuns(bool running) = 0;
};

class Battle {
public:
    // Whose frame a frame of a battle is: the graphics program's own (WaitFrame btlgfx_main.asm:425-439), or a
    // one-frame command the battle program asks for (BtlGfx_01 :392-409), on which one party slot's look is
    // refreshed — the loop's own frame wait (BattleLoop battle_main.asm:72-73), whose look refresh and clock run on
    // the loop's frame, or another, the wrap-up's.
    enum class FrameWait : std::uint8_t { TheGraphicsPrograms, TheBattles, TheLoops };

    // A battle's answers on `machine`, writing through `cells` and running the frame's work through `stack`, telling
    // `hooks`; `danceKeptRun` is the cartridge's run of the backgrounds a dance keeps (danceKeepsBackground()). The
    // four references must outlive the battle.
    Battle(Machine& machine, CellWriter& cells, FieldStack& stack, BattleHooks& hooks, DanceKeptRun danceKeptRun);

    Battle(const Battle&) = delete;
    Battle& operator=(const Battle&) = delete;

    // The monsters' sprites, which the pincer sides are laid out from. Must outlive the battle.
    void useMonsterSprites(const MonsterSprites& sprites) { monsterSprites_ = &sprites; }

    // A battle's run begins with no frame run, no script played, the party's running and battle time not stopped,
    // its frames spent as `frames` gives them; `frames` must outlive the run. end() ends it.
    void begin(const FrameSource& frames);
    void end();
    [[nodiscard]] bool running() const { return frames_ != nullptr; }
    // How the run goes: Running from begin() until it settles.
    [[nodiscard]] HandedCourse course() const { return course_; }
    // The battle closed on the field's stack: TerminateBattle's return reached where its close call armed it
    // (FieldStack::graphicsCalled()).
    void close() { course_ = HandedCourse::Ended; }
    // The step under way went no further: the engine's guard abandoned the call it ran in.
    void stall() { course_ = HandedCourse::Stalled; }
    // The step under way reached the reset vector's code (routines::kJmpReset): the console resets there.
    void endInAReset() { course_ = HandedCourse::Reset; }
    // The frames run since the run began.
    [[nodiscard]] std::uint64_t framesRun() const { return framesRun_; }

    // The loop's frame wait is next: the next one-frame call is the loop's, not a wrap-up's.
    void reachedTheLoopsFrameWait() { atTheLoopsFrameWait_ = true; }
    // `call` answered as the graphics program answers it in a running battle, and handed to the field's stack as the
    // call the next step's entry takes its registers from, unless it is made while another call's answer runs. At the
    // loop's frame wait, at whatever depth the loop runs, the frame interrupt's frame is laid with the loop's call's Y
    // and overflow; a loop frame wait the console crashes at on its next interrupt, or whose stack lies outside work
    // RAM, stalls the run there and is answered with nothing.
    void answer(const GraphicsCall& call);
    // A call's answer is running: a call made now is made inside it.
    [[nodiscard]] bool answering() const { return answersUnderWay_ > 0; }
    // The graphics program's routine `call`'s command runs on the machine, as its handler is entered (the command's
    // place in its table in X, the accumulator narrow, the index registers wide): an item obtained added or the
    // items obtained merged. False for the menu queue's position ($0D), which has no answer; true for every other
    // command, which waits on the screen or the sound or does nothing on a parked machine.
    [[nodiscard]] bool runTheCommandsRoutine(const GraphicsCall& call);

    // The byte handed for the frame's own work to leave below the records, laid over the interrupt's at every wait;
    // none when the frame's work leaves nothing there.
    [[nodiscard]] std::optional<std::uint8_t>& handedBelowTheRecords() { return handedBelowTheRecords_; }
    // The frame the frame interrupt leaves below `call`'s frame wait, every byte of it known (byteTheInterruptLeaves()
    // in cartridge/frame/interrupt_frame.h) — its statuses and Y, taken from `call`, at the loop's own wait alone
    // (`theLoopsWait`) — and the handed byte over $15DB.
    void layWhatTheInterruptLeavesAtTheWait(const GraphicsCall& call, bool theLoopsWait = false);
    // The same at a wait whose stack pointer is `waitStackPointer`, with `loopsCall` the loop's call at a loop frame
    // wait.
    void layTheInterruptsFrameAtAWait(std::uint16_t waitStackPointer,
                                      std::optional<RegistersAtTheLoopsCall> loopsCall = std::nullopt);

    // The opening's answer ($00, BtlGfx_00 btlgfx_main.asm:379-384): what InitBattleGfx (:2217-2322) lays for the
    // battle program (layTheOpening()), then the party's sheets loaded and looks opened (openTheLooks(), InitCharGfx
    // at :2322), all before the loop's first frame wait. A running battle then runs the opening's frames.
    void answerTheOpening();
    // What the opening lays for the battle program: the field's background word copied (:2247-2248), the scene set
    // up (layTheMonsters()), the pincer sides, the HUD's lines worked out (InitCharMenuOrder :2259), the
    // equipment-changed flags cleared and the items obtained emptied.
    void layTheOpening();
    // The scene set up, at the opening and at the final battle's next stage (_c10fe0 :2180-2211, from _c10076 :157
    // at a stage): the wallpaper (:2193-2195), every monster aimed at (:2197-2198), scene_init run (:2201), and the
    // monsters standing from the formation's monsters present (_c10e86 :2011-2013, :2203-2206).
    void layTheMonsters();
    // A formation change's lay ($04 holding $12, GfxCmd_12 :22118-22167), at a plain change and after a stage's
    // scene: the layout cell reset (:22143-22144), the pincer sides (InitMonsterPos :22149) and the monsters standing
    // from the command's fourth byte (:22155-22158). The monsters aimed at are left as the AI keeps them.
    void layTheFormationChange(std::uint8_t monstersShown);
    // The monsters on each side of a pincer (InitMonsterPos :2854-2857), from the port's layout of the monsters the
    // battle program loaded. Throws std::logic_error with no monsters' sprites.
    void layThePincerSides();

    // The party's looks as the opening leaves them, run by the cartridge's own routines: the looks' cells cleared as
    // the graphics program's start clears them (_c2d3d5 :43450-43460), the statuses copied (InitBattleGfx :2257),
    // the four sheets loaded — which writes each party block's row byte — and a fade turn and a look refresh for
    // each party slot (InitCharGfx :8489-8502), then the copy and one more refresh (BtlGfx_00 :382, BtlGfx_01
    // :396-398). The frame counter it steps is $0098; the opening's frames, which step $0E, are a running battle's.
    void openTheLooks();
    // The four sheets loaded again, as the final battle's next stage loads them (_c10076 :165,
    // InitCharGfxFinalBattle :8481-8483).
    void loadThePartysSheets();
    // The four slots' vanish counts zeroed, as the final battle's scroll zeroes them with the rest of $6178-$6235
    // (BtlGfx_0c :144-148); the fade under way ($7B6A) is left.
    void cutTheVanishFades();
    // One frame of the vanish fade, as the interrupt counts it (UpdateCharPal at :1738, the frame counter stepped
    // at :1774).
    void countTheVanishFade();
    // The statuses copied for the graphics program and one party slot's look refreshed, as a one-frame command does
    // both (BtlGfx_01 :396-398).
    void refreshALook();

    // `laid` laid into the cells, as the battle's first loop step is reached.
    void layTheFirstStep(const FirstStepLaid& laid);

    // The script `call` asks to play, read from the queue, the params blocks, the numeral buffers and the call's
    // message variables as they stand.
    [[nodiscard]] std::vector<ScriptCommandRead> scriptAsItStands(const GraphicsCall& call);

    // One frame of a running battle, as the interrupt's body and the frame wait run it: the countdown, the vanish
    // fade's turn and the counters, the facings, the look refresh of a frame that is the battle's, then the clock.
    void runFrame(Frame frame, FrameWait wait = FrameWait::TheGraphicsPrograms);

private:
    // The party block's row bytes `script`'s animations walk, toggled as the animations toggle them when they play:
    // a party attacker's whose Row command it animates (CmdAnim_14 btlgfx_main.asm:27184-27197), and every party
    // member an R. Polarity in it was aimed at, but one it bounced off or that showed a shield block (InitAnim
    // :25747-25767, $80/$54 :30661-30673). The row the picture shows is the graphics program's own.
    void toggleTheRowsTheScriptWalks(std::span<const ScriptCommandRead> script);
    // The background shown changed by each dance `script` animates with a new background, as the Dance command's
    // animation changes it when it plays (CmdAnim_13 btlgfx_main.asm:27728-27738, land_nor_chg :27699): the
    // animation's background written unless the cartridge's run keeps the one shown (danceKeepsBackground()).
    void layTheBackgroundTheScriptChanges(std::span<const ScriptCommandRead> script);
    // The script answer: its frames, its lays and its tail.
    void playTheScript(const GraphicsCall& call);

    void writeByte(std::uint32_t at, std::uint8_t value);
    void writeWord(std::uint32_t at, std::uint16_t value);
    void writeBytes(std::uint32_t at, std::span<const std::uint8_t> bytes);
    [[nodiscard]] std::uint8_t readByte(std::uint32_t at);
    [[nodiscard]] std::uint16_t readWord(std::uint32_t at);
    [[nodiscard]] std::vector<std::uint8_t> readBytes(std::uint32_t at, std::uint32_t count);

    retropp::Vm::SNES& vm_;
    Machine::Routines& routines_;
    CellWriter& cells_;
    FieldStack& stack_;
    BattleHooks& hooks_;
    DanceKeptRun danceKeptRun_;
    const MonsterSprites* monsterSprites_ = nullptr;
    std::optional<std::uint8_t> handedBelowTheRecords_;

    // The run under way: its course, its frames, the frames run and the scripts played so far.
    HandedCourse course_ = HandedCourse::Running;
    const FrameSource* frames_ = nullptr;
    std::uint64_t framesRun_ = 0;
    std::size_t scripts_ = 0;
    // The next one-frame call is the loop's frame wait.
    bool atTheLoopsFrameWait_ = false;
    // The graphics program has stopped the party's running (w7e629a): from the celebration ($08) to the battle's
    // close, and from the final battle's scroll ($0C) to the next stage's first frame wait.
    bool runningStopped_ = false;
    // The final battle's scroll ($0C) has been asked for since the loop's last frame wait: battle time stops for the
    // script that follows it (BtlGfx_0c :135 to GfxCmd_12's :22104).
    bool scrolling_ = false;
    // The clock is running on the loop's frame: a menu it opens leaves the menu queue update's returns where the real
    // machine's do.
    bool clockOnTheLoopsFrame_ = false;
    // The loop's frame wait being answered, whose frame's work runs on the loop's frame below it.
    std::optional<GraphicsCall> loopsWaitCall_;
    // The calls whose answers are running: more than one while the clock, run inside a frame wait, makes a call.
    int answersUnderWay_ = 0;
};

}  // namespace ostinato::cartridge
