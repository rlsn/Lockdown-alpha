#pragma once

#include "CoreMinimal.h"

// What this viewer's own eyes last had of every other contender: built only from the units of the authorized frames the
// server sent this player, never from a public position or another seat. The minimap's fading ghosts and the glide to the
// killer read it. Local presentation; nothing here is sent or saved.
namespace LDSight
{
    inline constexpr double GhostSeconds = 3.;
    struct FSample
    {
        FGuid Contender;
        // The unit's observer-local handle in that frame: an observed death names only it.
        FGuid Handle;
        FVector AtCm = FVector::ZeroVector;
    };
    struct FSeen
    {
        FGuid Contender;
        FGuid Handle;
        FVector AtCm = FVector::ZeroVector;
        double SeenAt = 0.;
        // In the last frame observed.
        bool bVisible = false;
        // Left the view by dying in it: the player saw where it went, so no ghost stays.
        bool bDied = false;
    };
    // 1 at the moment it was last seen, fading linearly to 0 at GhostSeconds.
    LOCKDOWN_API float GhostAlpha(double AgeSeconds);

    class LOCKDOWN_API FMemory
    {
    public:
        // One authorized frame of the own (Match, Life); another match or life starts empty. Died: the handles
        // whose deaths this viewer saw lately.
        void Observe(uint32 InMatch, uint32 InLife, double Now, TConstArrayView<FSample> Visible, TConstArrayView<FGuid> Died);
        const FSeen* Find(const FGuid& Contender) const;
        // The contenders that left the view less than GhostSeconds ago.
        void Ghosts(double Now, TArray<FSeen>& Out) const;
        // Where Contender stood when the life (InMatch, InLife) last saw anything, while it was in view then and that was at
        // most WithinSeconds ago.
        const FSeen* VisibleAtEnd(uint32 InMatch, uint32 InLife, const FGuid& Contender, double Now, double WithinSeconds) const;
        uint32 GetMatch() const { return Match; }
        uint32 GetLife() const { return Life; }
        void Reset() { *this = FMemory(); }
    private:
        uint32 Match = 0;
        uint32 Life = 0;
        double LastFrameAt = -1.;
        TArray<FSeen> Rows;
    };
}
