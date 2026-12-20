#include "Framework/LDGameMode.h"
#include "Framework/LDPlayerController.h"
#include "Character/LDCharacter.h"
#include "Combat/LDCombatDirector.h"
#include "Vision/LDVisionDirector.h"
#include "Region/LDMapRegistry.h"

// Mechanic presentation events (ELDMechanicFx): only who sees them hears of them; never a rule.
void ALDGameMode::ShowBodyMechanicFx(const FLDCombatBodyRef& Body, const ALDCharacter& Actor, ELDMechanicFx Kind, const FVector& At,
    const FVector& Other, uint8 Elements, uint8 Strength, const FGuid& Pusher)
{
    ForEachBodyFxViewer(Body, Actor, [this, &Body, Kind, &At, &Other, Elements, Strength, &Pusher](ALDPlayerController& Recipient)
    {
        const bool bOwn = Recipient.OwnerState.ContenderId == Body.Victim.EntityId;
        FGuid Handle;
        uint32 Epoch = 0;
        if (!bOwn && Vision) { Vision->FindObservedHandle(Recipient, Body, Handle, Epoch); }
        const bool bPushed = Pusher.IsValid() && Recipient.OwnerState.ContenderId == Pusher;
        Recipient.ClientMechanicFx(Kind, At, Other, Elements, Strength, Handle, Epoch, bOwn ? Body.Victim.Life : 0, bPushed);
    });
}

void ALDGameMode::ShowPointMechanicFx(ELDMechanicFx Kind, const FVector& At, const FVector& Other, uint8 Elements, uint8 Strength,
    const FGuid& Involved)
{
    if (At.ContainsNaN() || Other.ContainsNaN()) { return; }
    const ULDMapRegistry* Registry = GetWorld() ? GetWorld()->GetSubsystem<ULDMapRegistry>() : nullptr;
    for (const auto& Pair : Contenders)
    {
        ALDPlayerController* Recipient = Pair.Key.Get();
        const FLDContenderRecord& Member = Pair.Value;
        if (!Recipient || Member.Kind != ELDContenderKind::Human || Member.bLeft || Member.bDisconnected) { continue; }
        const bool bInvolved = Involved.IsValid() && Member.State.ContenderId == Involved;
        if (!bInvolved)
        {
            // A point is shown to a living viewer who sees it (or the other end of a link) from where it stands.
            const FLDLifeRecord* Viewer = Lives.Find(Member.Session);
            if (!Viewer || Viewer->Phase != ELDLifePhase::Alive || !Viewer->Actor.IsValid() || !Vision || !Registry) { continue; }
            const FVector Foot = ALDCombatDirector::FootOf(*Viewer->Actor.Get());
            const bool bSees = Vision->TraceSight(Foot, At, Registry->Revision()) == ELDSightResult::Visible
                || (Kind == ELDMechanicFx::ChainHop && Vision->TraceSight(Foot, Other, Registry->Revision()) == ELDSightResult::Visible);
            if (!bSees) { continue; }
        }
        Recipient->ClientMechanicFx(Kind, At, Other, Elements, Strength, FGuid(), 0, 0, bInvolved);
    }
}
