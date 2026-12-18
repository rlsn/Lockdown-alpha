#pragma once
#include "CoreMinimal.h"
#include "Development/LDDemoContentDefinitions.h"
#include "Development/LDGrowthProtocol.h"
#include "Framework/LDMatchTimeline.h"
#include "UI/LDHUDModel.h"

// The build workshop's read model (APP_SPEC §7 构筑): catalog facts and own-view summaries the workshop, the rule board and
// the library draw. Pure presentation over the own progression view and the approved catalog; nothing here decides a rule.
namespace LDWorkshop
{
    // A card's catalog facts for its frame: the type sets the shape, the form the library group.
    struct FCardFacts
    {
        bool bKnown=false;
        ELDCardForm Form=ELDCardForm::Body;
        ELDCardType Type=ELDCardType::Trigger;
    };
    LOCKDOWN_API FCardFacts CardFacts(FName Card,const FLDDemoContentDefinitions* Content);
    // A rule board column head: the learned active's (or the dash's) icon, name, momentum cost and cooldown and the elements it
    // applies; 普攻 shows its glyph, 本体 the holder. An empty Q/W/E slot is bEmpty.
    struct FColumnHead
    {
        FString Name;
        FString IconId;
        FString Glyph;
        FString Momentum;
        FString Cooldown;
        TArray<ELDDemoElement> Elements;
        bool bEmpty=false;
    };
    // The head shows the slot's delivery: its momentum, cooldown and elements.
    LOCKDOWN_API FColumnHead ColumnHead(LDHUD::EStorageColumn Column,FName Active,const FString& HolderName,
        const FLDDemoContentDefinitions* Content);
    // The reaction name of two elements, empty when they do not react.
    LOCKDOWN_API FString ReactionName(ELDDemoElement First,ELDDemoElement Second);
    // Whether the workshop opens full screen now: a rest's build and return steps, and the own death wait. Every
    // other moment (the field) keeps it to the bottom of the screen.
    LOCKDOWN_API bool FullScreen(bool bRest,ELDRestStep Step,bool bDeadWait);

    // ---- Predictable build changes (APP_SPEC §7 将失去): every change is judged by growth's own rule function on the own
    // view's build, so the cards the server returns with it (dependents, a replaced card, the cards a delivery cannot carry)
    // count as they will.
    // The milestone points of a growth build: allocated points plus one per installed card naming a stat (LDMilestones).
    LOCKDOWN_API LDMilestones::FStatPoints BuildMilestonePoints(const FLDGrowthBuild& Build,const FLDDemoContentDefinitions& Content);
    struct FBuildChange
    {
        // Growth's rule accepts the change now (else the server refuses it and nothing is lost).
        bool bApplies=false;
        // The tiers the change loses ("【回本】【千层】"), empty when none.
        FString Lost;
        // The installed cards that go back to the library with it, the moved or uninstalled card itself excluded.
        int32 Returned=0;
    };
    // The change Apply makes to the own view's build (its arguments: the current build and the result to fill), judged as above.
    LOCKDOWN_API FBuildChange JudgeChange(const FLDProgressionView& View,const FLDDemoContentDefinitions& Content,uint16 Moved,
        TFunctionRef<ELDGrowthReason(const FLDGrowthBuild&,FLDGrowthBuild&)> Apply);
    // UninstallCard of Serial (ApplyUninstallCard: the cards needing a term only it gave go back too).
    LOCKDOWN_API FBuildChange UninstallChange(const FLDProgressionView& View,const FLDDemoContentDefinitions& Content,
        const LDProgression::FBuildContext& Context,uint16 Serial);
    // InstallCard of Serial onto Target, replacing Replacing (0: none) (ApplyInstallCard: a move's old host keeps only what is
    // still legal without it).
    LOCKDOWN_API FBuildChange InstallChange(const FLDProgressionView& View,const FLDDemoContentDefinitions& Content,
        const LDProgression::FBuildContext& Context,uint16 Serial,const FLDCardTarget& Target,uint16 Replacing);
    // SetDelivery and SetNonAttack of Slot (ApplySetDelivery, ApplySetNonAttack: the cards the new delivery or 非攻击 cannot
    // carry go back).
    LOCKDOWN_API FBuildChange DeliveryChange(const FLDProgressionView& View,const FLDDemoContentDefinitions& Content,
        const LDProgression::FBuildContext& Context,uint8 Slot,FName Delivery);
    LOCKDOWN_API FBuildChange NonAttackChange(const FLDProgressionView& View,const FLDDemoContentDefinitions& Content,
        const LDProgression::FBuildContext& Context,uint8 Slot,bool bNonAttack);
    // A stat refund of Count points of StatId (ApplyRespec's single-point form).
    LOCKDOWN_API FBuildChange RefundChange(const FLDProgressionView& View,const FLDDemoContentDefinitions& Content,FName StatId,int32 Count);
    // The confirm line's tail when cards go back with the change: " · 连带卸下 2 张牌".
    LOCKDOWN_API FString ReturnedTail(int32 Returned);

    // ---- Rolling figures: two texts the page already states, never a value of their own. ----
    // From on its way to To (K 0..1): the first number of each is mixed when the words around it agree; otherwise, and from
    // K 1 on, To itself.
    LOCKDOWN_API FString RollFigure(const FString& From,const FString& To,float K);
    // To's number minus From's ("+1.5%", "−3"); empty when they agree or the words around the numbers differ.
    LOCKDOWN_API FString FigureDelta(const FString& From,const FString& To);
    // A figure that rolls to each new text it is asked to show; the first is taken at once.
    struct FFigureRoll
    {
        FString From,To;
        double At=-1.;
        FString Shown(const FString& Target,double Now,double Duration=.2)
        {
            if(To.IsEmpty()){To=Target;}
            else if(!To.Equals(Target,ESearchCase::CaseSensitive)){From=Mixed(Now,Duration);To=Target;At=Now;}
            return Mixed(Now,Duration);
        }
    private:
        FString Mixed(double Now,double Duration) const
        {return At<0.||Now-At>=Duration?To:RollFigure(From,To,1.f-FMath::Square(1.f-FMath::Clamp(float((Now-At)/Duration),0.f,1.f)));}
    };

    // What one more copy of a build card adds on a skill of delivery Mode, by the craft merge itself (LDSkillCraft::AddCopy of
    // CopiesAfter-1 then CopiesAfter copies): a line when that copy changes no effect (only its cost and a slot), when some of
    // its rows stay as they were (a swap, a cleanse: named), or when its breach or burn layers pass the per-hit cap (COMBAT.BreachMaxStacks, BurnMaxStacks); empty otherwise, or when the card
    // carries a modifier the merge does not fold (no claim without the rule behind it).
    LOCKDOWN_API FString CopyStackNote(const FLDDemoContentDefinitions& Content,ELDDemoTargetMode Mode,FName Card,int32 CopiesAfter);
    // Whom a card's growth or takedown effect counts (the combat handlers' own conditions): K17 skill growth only on hits on
    // players; A13 hit growth on players and monsters at CARDS.HitGrowth*Progress each; Y20 kill growth and takedown
    // resets only on players' deaths (kills and assists).
    LOCKDOWN_API TArray<FString> CardTargetNotes(const FLDDemoContentDefinitions& Content,FName Card);
    // The undo a later build command voided: "购买「X」已不能撤回…" when Before offered an undo that After (same match and
    // life, a later build revision) no longer offers; empty otherwise (an undo taken, a new life).
    LOCKDOWN_API FString UndoLapsedLine(const FLDProgressionView& Before,const FLDProgressionView& After,const FLDDemoContentDefinitions* Content);
}
