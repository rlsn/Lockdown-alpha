#pragma once
#include "CoreMinimal.h"
#include "UI/LDHUDModel.h"

namespace LDUIPaint { struct FContext; }

// The combat death recap panel's painted blocks (display only), at a fixed readable type size that never shrinks to fit:
// the attacker list (LDHUD::FDamageListView::Attackers: seat dot, name, the health/shield bar of its share, amount and
// share, its kill tag, then its largest moves as smoky tags), the 控制来源 block (LDHUD::FDeathTimelineView::Sources: seat
// dot, name, control kind tags, a seconds bar and X.X秒, or a short hint when nothing controlled the player) and the 15 s
// timeline (only the -15/-10/-5 s and 阵亡 marks and the 100%/50% reference lines; the health area green to red and the
// shield cyan as steps, the heavy hits marked, the merged per-source control band above, labels that never overlap).
// Sizes are 1080p px; Scale is the HUD text scale (the list and the block grow with it, the chart keeps its size).
namespace LDRecapChain
{
    inline constexpr float TimelineH=150.f;
    LOCKDOWN_API float AttackersHeight(int32 Rows, float Scale);
    LOCKDOWN_API float ControlSourcesHeight(int32 Rows, float Scale);
    LOCKDOWN_API void PaintAttackers(const LDUIPaint::FContext& P, TConstArrayView<LDHUD::FDeathAttackerRow> Rows, float Scale);
    // B4: the attacker row under local Y (the list's own space; INDEX_NONE over the title or past the rows). While the cursor
    // rests on a row with a composition (FDeathAttackerRow::bCallout: the fatal composition, or any attacker's main skill)
    // PaintAttackers adds a callout: ★ and the recipe name in leaning gold, then each build card's 22 px picture and name.
    LOCKDOWN_API int32 AttackerRowAt(double Y, int32 Rows, float Scale);
    // The row whose callout shows over Hovered: itself when it has one, else (the fatal attacker's row) the composition row's;
    // INDEX_NONE for none.
    LOCKDOWN_API int32 CalloutRowOf(TConstArrayView<LDHUD::FDeathAttackerRow> Rows, int32 Hovered);
    LOCKDOWN_API void PaintControlSources(const LDUIPaint::FContext& P, TConstArrayView<LDHUD::FDeathControlSource> Sources, float Scale);
    // Reveal (0..1) draws the chart on: the health line runs left to right up to RevealSweep, each hit mark appearing as it
    // passes, then the last (killing) hit lands. 1 is the whole chart at rest.
    inline constexpr float RevealSweep=.8f;
    LOCKDOWN_API void PaintTimeline(const LDUIPaint::FContext& P, const LDHUD::FDeathTimelineView& View, float Reveal=1.f);
}
