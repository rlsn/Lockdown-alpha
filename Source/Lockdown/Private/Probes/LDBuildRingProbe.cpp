#include "Probes/LDBuildRingProbe.h"

#if WITH_DEV_AUTOMATION_TESTS
#include "Containers/Ticker.h"
#include "Development/LDDevTestProtocol.h"
#include "Dom/JsonObject.h"
#include "Engine/World.h"
#include "Framework/LDGameMode.h"
#include "Framework/LDGameState.h"
#include "Framework/LDPlayerController.h"
#include "Misc/CommandLine.h"
#include "Misc/FileHelper.h"
#include "Misc/Parse.h"
#include "Misc/Paths.h"
#include "Serialization/JsonSerializer.h"
#include "UI/LDChoicesPanel.h"
#include "UI/LDComponentStorage.h"
#include "UI/LDControlSettings.h"
#include "UI/LDHUD.h"
#include "UI/LDStatBar.h"
#include "UI/LDUIRoot.h"
#include "UI/LDWorkshop.h"
#include "Development/LDBreakoutPresets.h"
#include "Combat/LDCombatElements.h"
#include "UnrealClient.h"

namespace LDDemoTests
{
class FBuildRingProbe:public TSharedFromThis<FBuildRingProbe>
{
public:
    TWeakObjectPtr<ALDPlayerController> Owner;
    FString Output;
    TArray<TSharedPtr<FJsonValue>> Checks,Shots;
    TSharedRef<FJsonObject> Facts=MakeShared<FJsonObject>();
    FString Error;
    double Began=FPlatformTime::Seconds();
    double At=0.,Due=0.;
    int32 Stage=0,Step=0,Shot=0;
    bool bCapturing=false;
    int32 Width=0,Height=0;
    using EHit=ULDWorkshop::EHit;

    bool Check(bool bPassed,const FString& Name,const FString& Detail=FString())
    {
        auto Row=MakeShared<FJsonObject>();Row->SetStringField(TEXT("name"),Name);Row->SetBoolField(TEXT("passed"),bPassed);
        if(!Detail.IsEmpty()){Row->SetStringField(TEXT("detail"),Detail);}
        Checks.Add(MakeShared<FJsonValueObject>(Row));
        if(!bPassed&&Error.IsEmpty()){Error=Name+TEXT(": ")+Detail;}
        return bPassed;
    }
    bool Finish()
    {
        auto Report=MakeShared<FJsonObject>();
        Report->SetBoolField(TEXT("passed"),Error.IsEmpty());Report->SetStringField(TEXT("error"),Error);
        Report->SetNumberField(TEXT("stage"),Stage);Report->SetArrayField(TEXT("checks"),Checks);Report->SetArrayField(TEXT("screenshots"),Shots);
        Report->SetObjectField(TEXT("facts"),Facts);
        FString Text;FJsonSerializer::Serialize(Report,TJsonWriterFactory<>::Create(&Text));
        FFileHelper::SaveStringToFile(Text,*FPaths::Combine(Output,TEXT("BuildRing.json")),FFileHelper::EEncodingOptions::ForceUTF8WithoutBOM);
        FPlatformMisc::RequestExit(false);
        return false;
    }
    bool Dev(ALDPlayerController& PC,ELDDevTestOp Op,int64 Amount,FName Definition=NAME_None)
    {
        ELDGrowthReason Reason=ELDGrowthReason::None;
        const uint64 Request=PC.SubmitDevTest(Op,Amount,Reason,Definition,0,0);
        return Request!=0;
    }
    void Resize(ALDPlayerController& PC,int32 InWidth,int32 InHeight)
    {
        if(InWidth==Width&&InHeight==Height){return;}
        Width=InWidth;Height=InHeight;
        PC.ConsoleCommand(FString::Printf(TEXT("r.SetRes %dx%dw"),Width,Height),true);
        Due=FPlatformTime::Seconds()+.8;
    }
    // One screenshot at a time; true while it is still on its way.
    bool Capture(const FString& Name)
    {
        if(FScreenshotRequest::IsScreenshotRequested()){return true;}
        if(!bCapturing)
        {
            FScreenshotRequest::RequestScreenshot(FPaths::Combine(Output,Name),true,false);
            Shots.Add(MakeShared<FJsonValueString>(Name));
            bCapturing=true;
            return true;
        }
        bCapturing=false;
        return false;
    }
    ULDWorkshop* Ring(ALDPlayerController& PC) const {return PC.HUDUI?PC.HUDUI->Workshop.Get():nullptr;}
    ULDChoicesPanel* Tray(ALDPlayerController& PC) const {return PC.HUDUI?PC.HUDUI->ChoicesPanel.Get():nullptr;}
    ULDComponentStorage* Cards(ALDPlayerController& PC) const {return PC.HUDUI?PC.HUDUI->Storage.Get():nullptr;}
    bool Busy(ALDPlayerController& PC) const
    {
        return (Tray(PC)&&Tray(PC)->HasPendingRequest())||(Cards(PC)&&Cards(PC)->HasPendingRequest())
            ||(PC.HUDUI&&PC.HUDUI->StatBar&&PC.HUDUI->StatBar->HasPendingRequest());
    }
    void Open(ALDPlayerController& PC,bool bOpen)
    {
        ULDChoicesPanel* Panel=Tray(PC);
        if(!Panel||!PC.RootUI){return;}
        if(bOpen&&!Panel->IsTrayOpen()){PC.RootUI->ShowMainPanel(ELDUIMainPanel::Choices);}
        if(!bOpen&&Panel->IsTrayOpen()){Panel->ClosePanel();}
    }
    // The shots of one page state: configure, settle, capture.
    struct FShot
    {
        FString Name;
        int32 Width=1920,Height=1080;
        float Text=1.f;
        TFunction<void(ALDPlayerController&,ULDWorkshop&)> Setup;
    };
    TArray<FShot> Plan;
    bool RunPlan(ALDPlayerController& PC,double Now)
    {
        ULDWorkshop* Workshop=Ring(PC);
        if(!Workshop){Check(false,TEXT("The HUD has the build page"));return false;}
        if(Shot>=Plan.Num()){return false;}
        FShot& Next=Plan[Shot];
        if(Step==0)
        {
            Resize(PC,Next.Width,Next.Height);
            if(PC.Controls){PC.Controls->TextScale=Next.Text;}
            Workshop->PinHover(EHit::None,INDEX_NONE,INDEX_NONE);Workshop->SelectHand(INDEX_NONE);
            if(Next.Setup){Next.Setup(PC,*Workshop);}
            Due=FMath::Max(Due,Now+.45);Step=1;return true;
        }
        if(Now<Due){return true;}
        if(!bCapturing)
        {
            const TArray<FString> Problems=Workshop->LayoutProblems();
            Check(Problems.IsEmpty(),Next.Name+TEXT(": the page lays out without faults"),FString::Join(Problems,TEXT("; ")));
        }
        if(Capture(Next.Name)){return true;}
        Step=0;++Shot;
        return Shot<Plan.Num();
    }

    bool Tick(float)
    {
        const double Now=FPlatformTime::Seconds();
        if(Now-Began>600.){Check(false,TEXT("The build page capture finished in time"),FString::Printf(TEXT("stage %d step %d shot %d"),Stage,Step,Shot));return Finish();}
        ALDPlayerController* PC=Owner.Get();
        UWorld* World=PC?PC->GetWorld():nullptr;
        ALDGameState* GS=World?World->GetGameState<ALDGameState>():nullptr;
        if(!PC||!GS||!PC->GetLocalPlayer()){return true;}
        const FLDProgressionView* View=PC->ReadOwnProgression();
        const FLDPublicMatchView& Match=GS->PublicMatch;
        switch(Stage)
        {
        case 0:
            if(Match.Phase!=ELDMatchPhase::Lobby){return true;}
            PC->SetDemoReady(true);At=Now;Stage=1;return true;
        case 1:
            if(Now-At<.3){return true;}
            PC->StartDemoMatch();At=Now;Stage=2;return true;
        case 2:
            // The opening rest: skip it (retried until the field begins).
            if(Match.Phase==ELDMatchPhase::Development){At=Now;Stage=3;return true;}
            if(Match.Phase!=ELDMatchPhase::Rest||!View||Now-At<1.){return true;}
            Dev(*PC,ELDDevTestOp::SkipPreparation,0);At=Now;return true;
        case 3:
            if(!View||!PC->GetPawn()||PC->OwnerState.LifePhase!=ELDLifePhase::Alive||Now-At<1.5){return true;}
            // One DEV request at a time: peace first, the XP grant once it is answered.
            if(Step==0){Dev(*PC,ELDDevTestOp::SetPeaceful,1);Step=1;At=Now;return true;}
            if(!Dev(*PC,ELDDevTestOp::GrantExperience,400)){At=Now;return true;}
            At=Now;Due=Now+.8;Stage=4;Step=0;return true;
        case 4:
        {
            // Grant in small steps until six batches are banked: the rest takes two, leaving the mock's four.
            const int32 Batches=View?(View->bHasCardOffer?1:0)+View->BankedOffers.Num():0;
            if(Batches<6)
            {
                if(Now-At>20.){Check(false,TEXT("The DEV XP grant banks six card batches"),FString::Printf(TEXT("level %d batches %d"),View?View->Level:0,Batches));return Finish();}
                if(Now>Due&&Dev(*PC,ELDDevTestOp::GrantExperience,400)){Due=Now+.8;}
                return true;
            }
        }
            Facts->SetNumberField(TEXT("level"),View->Level);
            At=Now;Stage=40;return true;
        case 40:
            // The HUD's level-up flip of this real level-up (its read model samples on its own clock), as keyframes on a frozen
            // moment clock.
            if(!(PC->HUDUI&&PC->HUDUI->HasMomentLevelUp())&&Now-At<3.){return true;}
            Check(PC->HUDUI&&PC->HUDUI->HasMomentLevelUp(),TEXT("The XP grant's level-up reaches the HUD moment"));
            Plan.Reset();
            for(const float Age:{0.f,.04f,.08f,.12f,.5f,1.3f})
            {
                FShot& Key=Plan.AddDefaulted_GetRef();Key.Name=FString::Printf(TEXT("seq-levelup_%04dms.png"),int32(Age*1000.f+.5f));
                Key.Setup=[Age](ALDPlayerController& Owner,ULDWorkshop&){if(Owner.HUDUI){Owner.HUDUI->FreezeMoments(Age);}};
            }
            At=Now;Stage=41;Step=0;Shot=0;Due=Now+.5;return true;
        case 41:
            if(RunPlan(*PC,Now)){return true;}
            if(PC->HUDUI){PC->HUDUI->FreezeMoments(-1.f);}
            At=Now;Stage=5;Step=0;return true;
        case 5:
        {
            // The field HUD: the batches banked by the grant wait, some points are spent so others remain.
            if(Busy(*PC)||Now-At<.4){return true;}
            ULDStatBar* Bar=PC->HUDUI?PC->HUDUI->StatBar.Get():nullptr;
            if(!Bar){return true;}
            At=Now;
            if(Step==0){Bar->Allocate(2,6);Step=1;return true;}
            if(Step==1){Bar->Allocate(0,2);Step=2;return true;}
            Facts->SetNumberField(TEXT("field_batches"),(View->bHasCardOffer?1:0)+View->BankedOffers.Num());
            Facts->SetNumberField(TEXT("unspent"),double(View->UnspentPoints));
            Check(View->bHasCardOffer&&View->BankedOffers.Num()>=2,TEXT("The grant banks several card batches, all drawn"),
                FString::Printf(TEXT("head %d banked %d queued %d"),View->bHasCardOffer?1:0,View->BankedOffers.Num(),int32(View->QueuedCardOffers)));
            Open(*PC,false);
            // -LDBuildRingBreakdown: only the damage breakdown shots (拳师, a breakout build with punch cards: Q's breakdown,
            // then the body's basic attack).
            if(FParse::Param(FCommandLine::Get(),TEXT("LDBuildRingBreakdown"))&&!LDBreakoutPresets::All().IsEmpty())
            {
                const TArray<FLDBreakoutPreset>& Presets=LDBreakoutPresets::All();
                const FLDBreakoutPreset* Boxer=Presets.FindByPredicate([](const FLDBreakoutPreset& Each){return FString(Each.Id)==TEXT("breakout_boxer");});
                Dev(*PC,ELDDevTestOp::ApplyBreakoutPreset,0,FName(Boxer?Boxer->Id:Presets[0].Id));
                Stage=12;Step=0;At=Now;return true;
            }
            Stage=6;Step=0;Shot=0;Due=Now+1.;
            Plan.Reset();
            {
                FShot& Field=Plan.AddDefaulted_GetRef();Field.Name=TEXT("Page_Field_1920x1080.png");
                Field.Setup=[](ALDPlayerController&,ULDWorkshop& Page){Page.PinRing(false);};
                FShot& Rows=Plan.AddDefaulted_GetRef();Rows.Name=TEXT("Page_Field_Stats_1920x1080.png");
                // Show a staged point alongside the points already submitted on the hovered wedge.
                Rows.Setup=[this](ALDPlayerController& Owner,ULDWorkshop& Page)
                {
                    Page.PinRing(true);Page.PinHover(ULDWorkshop::EHit::Stat,INDEX_NONE,2);
                    Check(Owner.HUDUI&&Owner.HUDUI->StatBar&&Owner.HUDUI->StatBar->StageAllocation(2,1),
                        TEXT("The radial menu has one drafted point alongside its submitted points"));
                };
                FShot& Rows720=Plan.AddDefaulted_GetRef();Rows720.Name=TEXT("Page_Field_Stats_1280x720.png");Rows720.Width=1280;Rows720.Height=720;
                FShot& Closed=Plan.AddDefaulted_GetRef();Closed.Name=TEXT("Page_Field_ReadOnly_1920x1080.png");
                // The Workshop key on the field opens the page read-only: an option hovered shows its look-only line.
                Closed.Setup=[](ALDPlayerController& Owner,ULDWorkshop& Page)
                {
                    Page.FinishStatAllocation(false);
                    Page.PinRing(false);
                    if(Owner.HUDUI){Owner.HUDUI->ToggleWorkshop();}
                    Page.PinHover(ULDWorkshop::EHit::Option,0,0);
                };
            }
            return true;
        }
        case 6:
            if(RunPlan(*PC,Now)){return true;}
            Check(Tray(*PC)&&Tray(*PC)->IsTrayOpen(),TEXT("The Workshop key opens the build page read-only on the field"));
            // Picking on the field is allowed (PO 2026-11-30 quick pick), so no click is checked here.
            if(ULDWorkshop* Page=Ring(*PC)){Page->PinHover(EHit::None,INDEX_NONE,INDEX_NONE);}
            if(PC->HUDUI&&Tray(*PC)&&Tray(*PC)->IsTrayOpen()){PC->HUDUI->ToggleWorkshop();}
            if(!Error.IsEmpty()){return Finish();}
            Resize(*PC,1920,1080);
            Stage=7;Step=0;At=Now;return true;
        case 7:
        {
            // Spawn choice comes first; the build key must leave it operable.
            if(PC->OwnerState.LifePhase==ELDLifePhase::Dead)
            {
                if(Now-At<1.5){return true;}
                if(Tray(*PC)&&!Tray(*PC)->IsTrayOpen()&&PC->HUDUI){PC->HUDUI->ToggleWorkshop();}
                Check(Tray(*PC)&&Tray(*PC)->IsTrayOpen(),TEXT("The death wait accepts the build key"));
                Stage=8;Step=0;Shot=0;Due=Now+.3;
                Plan.Reset();
                FShot& Death=Plan.AddDefaulted_GetRef();Death.Name=TEXT("Page_Death_1920x1080.png");
                FShot& Shop=Plan.AddDefaulted_GetRef();Shop.Name=TEXT("Page_Death_Shop_1920x1080.png");
                Shop.Setup=[](ALDPlayerController&,ULDWorkshop& W){W.ShowTab(ULDWorkshop::ETab::Shop);W.PinHover(EHit::Shop,INDEX_NONE,0);};
                return true;
            }
            if(Now-At<2.){return true;}
            At=Now;
            if(Step==0){Dev(*PC,ELDDevTestOp::SetPeaceful,0);Step=1;return true;}
            Dev(*PC,ELDDevTestOp::SpawnGroundState,(Step++)%2==0?int64(ELDGroundStateKind::Fire):int64(ELDGroundStateKind::Miasma));
            // Stay "not dead" in the timer above: At moves with each spawn, the death resets it.
            return true;
        }
        case 8:
            if(RunPlan(*PC,Now)){return true;}
            if(ULDWorkshop* Page=Ring(*PC)){Page->ShowTab(ULDWorkshop::ETab::Offers);}
            Stage=9;Step=0;At=Now;return true;
        case 9:
            // Back alive, the field ends by DEV countdown skips; the first mid-match rest stocks the shop.
            if(Match.Phase==ELDMatchPhase::Rest&&View&&View->Shop.bStocked)
            {
                if(Now-At<1.5){return true;}
                // Like the mock: the first batch's card installed where it suggests, the next one kept in the library.
                if(Step<2)
                {
                    ULDChoicesPanel* Panel=Tray(*PC);
                    if(!Panel||Busy(*PC)||Now<Due){return true;}
                    if(Step==0){Open(*PC,true);}
                    if(View->bHasCardOffer){Panel->PickCard(View->CardOffer.OfferId,0,Step==0);}
                    ++Step;Due=Now+.8;return true;
                }
                if(Busy(*PC)||Now<Due){return true;}
                Stage=10;Step=0;Shot=0;Due=Now+1.;
                BuildRestPlan();
                return true;
            }
            if(Now-At<2.||PC->OwnerState.LifePhase!=ELDLifePhase::Alive){return true;}
            At=Now;
            if(Match.Phase==ELDMatchPhase::Development){Dev(*PC,ELDDevTestOp::AdvanceCountdown,60);}
            return true;
        case 10:
            if(RunPlan(*PC,Now)){return true;}
            // The room has one human: its menu pauses the match, closing it resumes (APP_SPEC §8).
            if(ULDWorkshop* Page=Ring(*PC)){Page->PinDrag(INDEX_NONE,INDEX_NONE,INDEX_NONE);}
            Open(*PC,false);
            Stage=11;Step=0;Shot=0;Due=Now+.5;
            Plan.Reset();
            {
                FShot& Menu=Plan.AddDefaulted_GetRef();Menu.Name=TEXT("Menu_SoloPaused_1920x1080.png");
                Menu.Setup=[](ALDPlayerController& Owner,ULDWorkshop&){if(Owner.RootUI&&!Owner.RootUI->IsMenuOpen()){Owner.RootUI->ToggleMenu();}};
            }
            return true;
        case 11:
            if(RunPlan(*PC,Now)){return true;}
            Check(World->IsPaused(),TEXT("The menu of a one-human room pauses the match"));
            if(PC->RootUI&&PC->RootUI->IsMenuOpen()){PC->RootUI->ToggleMenu();}
            Check(!World->IsPaused(),TEXT("Closing the menu resumes the match"));
            // Last (it resets the build): a breakout sample's max-level build, the page open with Q's damage breakdown.
            if(LDBreakoutPresets::All().IsEmpty()){return Finish();}
            Dev(*PC,ELDDevTestOp::ApplyBreakoutPreset,0,FName(LDBreakoutPresets::All()[0].Id));
            Stage=12;Step=0;At=Now;return true;
        case 12:
            // The R1 hotspot vote closes first, so its band never covers the hover shots.
            if(Now-At<9.){return true;}
            // Library cards for the hover shots (a build card, a growing body card, an element card) and two that complete a
            // recipe with the sample build (血契 on W, 钩索 on E), one DEV request at a time.
            {
                static const TCHAR* const HoverCards[]={TEXT("build_heavy"),TEXT("card_kill_streak"),TEXT("build_blaze"),TEXT("build_leech"),TEXT("build_snare")};
                if(Step<UE_ARRAY_COUNT(HoverCards))
                {
                    if(Now-At>=9.+Step*.8&&Dev(*PC,ELDDevTestOp::GrantCard,1,FName(HoverCards[Step]))){++Step;}
                    return true;
                }
                // 护身 beside the sample's 重击 on Q completes 重甲 for the recipe captures.
                if(Step==UE_ARRAY_COUNT(HoverCards))
                {
                    if(Now-At<9.+Step*.8){return true;}
                    ELDGrowthReason Refused=ELDGrowthReason::None;
                    if(PC->SubmitDevTest(ELDDevTestOp::InstallCard,0,Refused,TEXT("build_guard"),0,0)!=0){++Step;}
                    return true;
                }
                if(Now-At<9.+Step*.8+1.2){return true;}
            }
            Open(*PC,true);
            Stage=13;Step=0;Shot=0;Due=Now+1.;
            Plan.Reset();
            {
                FShot& Breakdown=Plan.AddDefaulted_GetRef();Breakdown.Name=TEXT("Page_Breakdown_1920x1080.png");
                Breakdown.Setup=[](ALDPlayerController&,ULDWorkshop& Page){Page.ProbeClick(EHit::Row,1,INDEX_NONE);};
                FShot& Basic=Plan.AddDefaulted_GetRef();Basic.Name=TEXT("Page_Breakdown_Basic_1920x1080.png");
                Basic.Setup=[](ALDPlayerController&,ULDWorkshop& Page){Page.ProbeClick(EHit::Row,0,INDEX_NONE);};
                // The three granted cards' hovers in the library (the PO's card-hover review: build, body, element).
                for(const TCHAR* Card:{TEXT("build_heavy"),TEXT("card_kill_streak"),TEXT("build_blaze")})
                {
                    FShot& Hover=Plan.AddDefaulted_GetRef();Hover.Name=FString::Printf(TEXT("Hover_%s_1920x1080.png"),Card);
                    const FName Id(Card);
                    Hover.Setup=[Id](ALDPlayerController&,ULDWorkshop& Page)
                    {
                        Page.ShowTab(ULDWorkshop::ETab::Library);
                        for(int32 Index=0;Index<Page.View().Batches.Num();++Index){Page.ExpandBatch(Index,false);}
                        const int32 At=Page.View().Hand.IndexOfByPredicate([&Id](const LDBuildRing::FCard& Each){return Each.Definition==Id;});
                        Page.PinHover(At==INDEX_NONE?EHit::None:EHit::Hand,INDEX_NONE,At);
                    };
                }
                // The first row that completes a recipe: its moment held at three ages, at rest, and what its hovers say.
                const auto FormedHost=[](const ULDWorkshop& Page)
                {return Page.View().Hosts.IndexOfByPredicate([](const LDBuildRing::FHost& Each){return Each.Column!=LDHUD::EStorageColumn::Body&&!Each.Recipes.IsEmpty();});};
                for(const int32 Ms:{220,480,800,0})
                {
                    FShot& Moment=Plan.AddDefaulted_GetRef();
                    Moment.Name=Ms>0?FString::Printf(TEXT("Recipe_Moment_%d_1920x1080.png"),Ms):FString(TEXT("Recipe_Rest_1920x1080.png"));
                    Moment.Setup=[this,FormedHost,Ms](ALDPlayerController&,ULDWorkshop& Page)
                    {
                        Page.PinHover(EHit::None,INDEX_NONE,INDEX_NONE);
                        // The body's breakdown closes first, so the skills show their cards.
                        if(Ms==220){Page.ProbeClick(EHit::Row,0,INDEX_NONE);}
                        const int32 Host=FormedHost(Page);
                        if(Check(Host!=INDEX_NONE,TEXT("The sample build completes a recipe"))){Page.PinRecipe(Host,Ms>0?Ms/1000.:-1.);}
                    };
                }
                FShot& RowHover=Plan.AddDefaulted_GetRef();RowHover.Name=TEXT("Recipe_HoverSkill_1920x1080.png");
                RowHover.Setup=[FormedHost](ALDPlayerController&,ULDWorkshop& Page){Page.PinHover(EHit::Row,FormedHost(Page),INDEX_NONE);};
                FShot& CardHover=Plan.AddDefaulted_GetRef();CardHover.Name=TEXT("Recipe_HoverCard_1920x1080.png");
                CardHover.Setup=[FormedHost](ALDPlayerController&,ULDWorkshop& Page)
                {
                    const int32 Host=FormedHost(Page);
                    const bool bAny=Page.View().Hosts.IsValidIndex(Host)&&!Page.View().Hosts[Host].Recipes[0].Cards.IsEmpty();
                    Page.PinHover(bAny?EHit::Installed:EHit::None,Host,bAny?Page.View().Hosts[Host].Recipes[0].Cards[0]:INDEX_NONE);
                };
                // The bag's card that completes a recipe: marked at rest, hovered, and dragged onto the skill it goes with.
                const auto Joining=[](const ULDWorkshop& Page)
                {return Page.View().Hand.IndexOfByPredicate([](const LDBuildRing::FCard& Each){return !Each.Joins.IsEmpty();});};
                FShot& Marked=Plan.AddDefaulted_GetRef();Marked.Name=TEXT("Join_Bag_1920x1080.png");
                Marked.Setup=[this,Joining](ALDPlayerController&,ULDWorkshop& Page)
                {
                    Page.ShowTab(ULDWorkshop::ETab::Library);Page.PinHover(EHit::None,INDEX_NONE,INDEX_NONE);
                    Check(Joining(Page)!=INDEX_NONE,TEXT("A card in the bag completes a recipe with the sample build"));
                };
                FShot& Told=Plan.AddDefaulted_GetRef();Told.Name=TEXT("Join_Hover_1920x1080.png");
                Told.Setup=[Joining](ALDPlayerController&,ULDWorkshop& Page){Page.PinHover(EHit::Hand,INDEX_NONE,Joining(Page));};
                FShot& Dragged=Plan.AddDefaulted_GetRef();Dragged.Name=TEXT("Join_Drag_1920x1080.png");
                Dragged.Setup=[Joining](ALDPlayerController&,ULDWorkshop& Page)
                {
                    Page.PinHover(EHit::None,INDEX_NONE,INDEX_NONE);
                    const int32 At=Joining(Page);
                    if(At!=INDEX_NONE){Page.PinDragHand(At,Page.View().Hand[At].Joins[0].Host);}
                };
                for(const float Text:{1.f,1.25f})
                {
                    FShot& Book=Plan.AddDefaulted_GetRef();Book.Name=FString::Printf(TEXT("Recipe_Book_1920x1080_%d.png"),FMath::RoundToInt(Text*100.f));Book.Text=Text;
                    Book.Setup=[](ALDPlayerController&,ULDWorkshop& Page){Page.PinDragHand(INDEX_NONE,INDEX_NONE);Page.ShowTab(ULDWorkshop::ETab::Recipes);Page.PinHover(EHit::Recipe,INDEX_NONE,1);};
                }
                FShot& Elements=Plan.AddDefaulted_GetRef();Elements.Name=TEXT("Recipe_Elements_1920x1080.png");
                Elements.Setup=[](ALDPlayerController&,ULDWorkshop& Page){Page.PinHover(EHit::Rules,INDEX_NONE,0);};
            }
            return true;
        case 13:
            if(RunPlan(*PC,Now)){return true;}
            return Finish();
        default: return Finish();
        }
    }
    void BuildRestPlan()
    {
        Plan.Reset();
        // Prefer a real candidate with a receiving skill, without changing the offers.
        const auto PreviewCandidate=[](ULDWorkshop& W,bool bDrag)
        {
            W.ShowTab(ULDWorkshop::ETab::Offers);
            for(int32 Batch=0;Batch<W.View().Batches.Num();++Batch)
            {
                const auto& Options=W.View().Batches[Batch].Options;
                const int32 Option=Options.IndexOfByPredicate([](const LDBuildRing::FOption& Card)
                    {return Card.bSuggestedFits&&Card.TargetHost>0&&!Card.bToBag;});
                if(Option==INDEX_NONE){continue;}
                if(bDrag){W.PinDrag(Batch,Option,Options[Option].TargetHost==1?2:1);}
                else{W.PinHover(EHit::Option,Batch,Option);}
                return;
            }
            if(bDrag){W.PinDrag(0,0,2);}
            else{W.PinHover(EHit::Option,0,1);}
        };
        for(const FIntVector& Case:{FIntVector(1920,1080,100),FIntVector(1280,720,100),FIntVector(1920,1080,125),FIntVector(1280,720,125)})
        {
            const FString Suffix=FString::Printf(TEXT("%dx%d_%d"),Case.X,Case.Y,Case.Z);
            FShot& Rest=Plan.AddDefaulted_GetRef();Rest.Name=TEXT("Page_Rest_Batches_")+Suffix+TEXT(".png");Rest.Width=Case.X;Rest.Height=Case.Y;Rest.Text=Case.Z/100.f;
            Rest.Setup=[PreviewCandidate](ALDPlayerController&,ULDWorkshop& W){PreviewCandidate(W,false);};
        }
        // The same option with Alt held: the equations spelled out.
        FShot& Spelled=Plan.AddDefaulted_GetRef();Spelled.Name=TEXT("Hover_option_alt_1920x1080.png");
        Spelled.Setup=[PreviewCandidate](ALDPlayerController&,ULDWorkshop& W){PreviewCandidate(W,false);W.PinFormula(true);};
        // The card installed on Q hovered: it keeps its skill's real numbers.
        FShot& Installed=Plan.AddDefaulted_GetRef();Installed.Name=TEXT("Hover_installed_q0_1920x1080.png");
        Installed.Setup=[](ALDPlayerController&,ULDWorkshop& W){W.PinFormula(false);W.ShowTab(ULDWorkshop::ETab::Offers);W.PinHover(EHit::Installed,1,0);};
        // Two batches open to compare, the last one's first option hovered.
        FShot& Two=Plan.AddDefaulted_GetRef();Two.Name=TEXT("Page_Rest_TwoOpen_1920x1080_100.png");
        Two.Setup=[](ALDPlayerController&,ULDWorkshop& W)
        {
            W.ShowTab(ULDWorkshop::ETab::Offers);
            const int32 Last=W.View().Batches.Num()-1;
            W.ExpandBatch(Last,true);W.PinHover(EHit::Option,Last,0);
        };
        // The same option dragged to the other open row, then cancelled.
        FShot& Drag=Plan.AddDefaulted_GetRef();Drag.Name=TEXT("Page_Rest_Drag_1920x1080_100.png");
        Drag.Setup=[PreviewCandidate](ALDPlayerController&,ULDWorkshop& W){W.ExpandBatch(W.View().Batches.Num()-1,false);PreviewCandidate(W,true);};
        FShot& Cancel=Plan.AddDefaulted_GetRef();Cancel.Name=TEXT("Page_Rest_Cancel_1920x1080_100.png");
        Cancel.Setup=[this](ALDPlayerController&,ULDWorkshop& W){Check(W.CancelInteraction(),TEXT("Escape cancels an active drag"));};
        // The W skill's detail (a click on its block) with its delivery tree open and one delivery hovered.
        FShot& Detail=Plan.AddDefaulted_GetRef();Detail.Name=TEXT("Page_Rest_Detail_1920x1080_100.png");
        Detail.Setup=[](ALDPlayerController&,ULDWorkshop& W)
        {
            W.PinDrag(INDEX_NONE,INDEX_NONE,INDEX_NONE);
            W.ProbeClick(EHit::Row,2,INDEX_NONE);W.ProbeClick(EHit::Deliveries,2,INDEX_NONE);W.PinHover(EHit::Choice,2,1);
        };
        FShot& Pair=Plan.AddDefaulted_GetRef();Pair.Name=TEXT("Page_Rest_Pair_1280x720_125.png");Pair.Width=1280;Pair.Height=720;Pair.Text=1.25f;
        Pair.Setup=[](ALDPlayerController&,ULDWorkshop& W)
        {
            W.CloseTree();W.ProbeClick(EHit::Rules,INDEX_NONE,1);W.ProbeClick(EHit::Pair,0,1);W.ProbeClick(EHit::Pair,1,3);
        };
        // The shop tab with an item hovered.
        FShot& Shop=Plan.AddDefaulted_GetRef();Shop.Name=TEXT("Page_Rest_Shop_1920x1080_100.png");
        Shop.Setup=[](ALDPlayerController&,ULDWorkshop& W){W.CloseTree();W.ShowTab(ULDWorkshop::ETab::Shop);W.PinHover(EHit::Shop,INDEX_NONE,1);};
        FShot& Shop720=Plan.AddDefaulted_GetRef();Shop720.Name=TEXT("Page_Rest_Shop_1280x720_100.png");Shop720.Width=1280;Shop720.Height=720;
        // The library tab by group with two cards marked for sale or trade.
        FShot& Library=Plan.AddDefaulted_GetRef();Library.Name=TEXT("Page_Rest_Library_1920x1080_100.png");
        Library.Setup=[](ALDPlayerController&,ULDWorkshop& W)
        {
            W.ShowTab(ULDWorkshop::ETab::Library);W.PinHover(EHit::None,INDEX_NONE,INDEX_NONE);
            for(int32 Index=0;Index<W.View().Batches.Num();++Index){W.ExpandBatch(Index,false);}
            for(int32 Index=0;Index<2&&Index<W.View().Hand.Num();++Index){W.ProbeClick(EHit::Mark,INDEX_NONE,Index);}
        };
        // The partner of an offered card goes on Q, then that offer: marked and hovered, and dragged onto Q. The offers are
        // dealt at random; with no such pair in them the last two shots show a plain offer.
        FShot& Partner=Plan.AddDefaulted_GetRef();Partner.Name=TEXT("Join_OfferBefore_1920x1080.png");
        Partner.Setup=[](ALDPlayerController& Owner,ULDWorkshop& W)
        {
            W.ShowTab(ULDWorkshop::ETab::Offers);
            if(!W.View().Hosts.IsValidIndex(1)){return;}
            const FString Delivery=LDHUD::DeliveryName(W.View().Hosts[1].Mode);
            for(const LDBuildRing::FBatch& Batch:W.View().Batches)
            {
                for(const LDBuildRing::FOption& Option:Batch.Options)
                {
                    for(const LDRecipeView::FEntry& Recipe:W.View().Recipes)
                    {
                        if(Recipe.Cards.Num()!=2||(!Recipe.Place.IsEmpty()&&Recipe.Place!=Delivery)){continue;}
                        const int32 Own=Recipe.Cards[0].Card==Option.Id?0:Recipe.Cards[1].Card==Option.Id?1:INDEX_NONE;
                        if(Own==INDEX_NONE||Recipe.Cards[1-Own].Element!=ELDDemoElement::None){continue;}
                        ELDGrowthReason Refused=ELDGrowthReason::None;
                        Owner.SubmitDevTest(ELDDevTestOp::InstallCard,0,Refused,Recipe.Cards[1-Own].Card,0,0);
                        return;
                    }
                }
            }
        };
        for(const bool bDrag:{false,true})
        {
            FShot& Offer=Plan.AddDefaulted_GetRef();Offer.Name=bDrag?TEXT("Join_OfferDrag_1920x1080.png"):TEXT("Join_Offer_1920x1080.png");
            Offer.Setup=[bDrag](ALDPlayerController&,ULDWorkshop& W)
            {
                for(int32 Batch=0;Batch<W.View().Batches.Num();++Batch)
                {
                    const auto& Options=W.View().Batches[Batch].Options;
                    const int32 At=Options.IndexOfByPredicate([](const LDBuildRing::FOption& Each){return !Each.Joins.IsEmpty();});
                    if(At==INDEX_NONE){continue;}
                    const int32 Host=Options[At].Joins[0].Host;
                    W.ExpandBatch(Batch,true);
                    if(bDrag){W.PinDrag(Batch,At,Host);}
                    else{W.PinHover(EHit::Option,Batch,At);}
                    return;
                }
            };
        }
    }
};

void StartBuildRingProbe(ALDPlayerController& PC)
{
    if(!FParse::Param(FCommandLine::Get(),TEXT("LDBuildRingProbe"))||!PC.GetLocalPlayer()||!PC.HasAuthority()){return;}
    auto Probe=MakeShared<FBuildRingProbe>();Probe->Owner=&PC;
    FParse::Value(FCommandLine::Get(),TEXT("LDBuildRingOutput="),Probe->Output);
    if(Probe->Output.IsEmpty()){Probe->Output=FPaths::ProjectSavedDir()/TEXT("BuildRing");}
    FTSTicker::GetCoreTicker().AddTicker(FTickerDelegate::CreateLambda([Probe](float Delta){return Probe->Tick(Delta);}));
}
}
#endif
