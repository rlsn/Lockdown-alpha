#include "Probes/LDUICoverageProbe.h"

#if WITH_DEV_AUTOMATION_TESTS
#include "Probes/LDProbeReport.h"
#include "Blueprint/WidgetTree.h"
#include "Components/EditableTextBox.h"
#include "Components/TextBlock.h"
#include "Containers/Ticker.h"
#include "Development/LDDevTestProtocol.h"
#include "Development/LDResearchWorkbench.h"
#include "Development/LDDemoContentDefinitions.h"
#include "AI/LDOpponentController.h"
#include "Components/ComboBoxString.h"
#include "Components/PanelWidget.h"
#include "Components/WidgetSwitcher.h"
#include "Dom/JsonObject.h"
#include "Engine/World.h"
#include "Framework/LDGameState.h"
#include "Region/LDMapRegistry.h"
#include "Framework/LDBuildBlueprintComponent.h"
#include "Framework/LDGameMode.h"
#include "Character/LDCharacter.h"
#include "Character/LDHumanoidVisualComponent.h"
#include "Animation/AnimSequence.h"
#include "Components/SkeletalMeshComponent.h"
#include "Camera/CameraActor.h"
#include "Camera/CameraComponent.h"
#include "EngineUtils.h"
#include "Combat/LDCombatElements.h"
#include "Combat/LDChainRules.h"
#include "UI/LDChainCodex.h"
#include "Framework/LDPlayerController.h"
#include "InputKeyEventArgs.h"
#include "NiagaraComponent.h"
#include "NiagaraFunctionLibrary.h"
#include "NiagaraSystem.h"
#include "Misc/CommandLine.h"
#include "Misc/FileHelper.h"
#include "Misc/Parse.h"
#include "Misc/Paths.h"
#include "HAL/FileManager.h"
#include "GameFramework/WorldSettings.h"
#include "Serialization/JsonSerializer.h"
#include "UI/LDControlSettings.h"
#include "UI/LDControlsPanel.h"
#include "UI/LDHUD.h"
#include "UI/LDUIRoot.h"
#include "UI/LDWidgets.h"
#include "UI/LDDevTestPanel.h"
#include "UI/LDWorkshop.h"
#include "UnrealClient.h"
#include "Core/LDLog.h"
#include "Probes/LDSlateProbeInput.h"
#include "World/LDCampMember.h"
#include "World/LDCampDirector.h"
#include "Navigation/LDNavigationComponent.h"
#include "Framework/Application/SlateApplication.h"
#include "Engine/UserInterfaceSettings.h"

namespace LDDemoTests
{
// Phase 2B: the probe pages read the segment's first objective row (F1's slot-0 flag, the arena).
static const FLDObjectiveView& FirstObjective(const FLDPublicMatchView& View)
{
    static const FLDObjectiveView None;
    return View.Objectives.IsEmpty() ? None : View.Objectives[0];
}

class FUICoverageProbe:public TSharedFromThis<FUICoverageProbe>
{
public:
    TWeakObjectPtr<ALDPlayerController> Owner;
    FString Output;
    TArray<TSharedPtr<FJsonValue>> Checks,Shots;
    FString Error;
    double Began=FPlatformTime::Seconds();
    double PageAt=0.,Due=0.;
    int32 Page=0,Combo=0,Step=0;
    int32 Width=0,Height=0;
    bool bCapturing=false,bFrontend=false,bClient=false,bAllSizes=false,bWide=false;
    TArray<FString> Missed;
    TWeakObjectPtr<UNiagaraComponent> ArtTestSmoke;
    bool bResearchSampleReceived=false,bResearchHostDenied=false;
    uint64 ResearchReadRequest=0,ResearchHostRequest=0;
    TWeakObjectPtr<ALDOpponentController> ResearchAI;
    uint32 ResearchOrders=0,ResearchActions=0,ResearchBuilds=0;
    // -LDUICoveragePages=A,B: only pages whose name starts with one of these are shot. The pages before them still run
    // (they are how the match gets there) without their shots, and the run ends after the last wanted page.
    TArray<FString> Wanted;
    FGuid BeforeVoteOffer;
    bool bReopenedVote=false;
    bool IsWanted(const FString& Name) const
    {
        if(Wanted.IsEmpty()){return true;}
        for(const FString& Prefix:Wanted){if(Name.StartsWith(Prefix)){return true;}}
        return false;
    }

    // One page: Enter runs every tick until it reports the page is up (or the page times out and is listed as missed).
    struct FPage
    {
        FString Name;
        TFunction<bool(ALDPlayerController&,double)> Enter;
        double Timeout=30.;
        bool bAllSizes=true;
        // >= 0: this page is shot at that one combo only, which Enter applies itself before it opens the page.
        int32 Only=-1;
    };
    TArray<FPage> Pages;
    struct FCombo {int32 W,H;float Text;const TCHAR* Tag;float Interface=1.f;};
    const FCombo Combos[6]={{1920,1080,1.f,TEXT("1080_100")},{1920,1080,1.25f,TEXT("1080_125")},{1280,720,1.f,TEXT("720_100")},{1280,720,1.25f,TEXT("720_125")},
        {2560,1080,1.f,TEXT("wide_100")},{1920,1080,1.f,TEXT("1080_ui110"),1.1f}};

    void Check(bool bPassed,const FString& Name,const FString& Detail=FString())
    {
        const TSharedRef<FJsonObject> Row=LDProbeReport::AddCheck(Checks,Name,bPassed);
        if(!Detail.IsEmpty()){Row->SetStringField(TEXT("detail"),Detail);}
        if(!bPassed&&Error.IsEmpty()){Error=Name+TEXT(": ")+Detail;}
    }
    bool Finish()
    {
        auto Report=MakeShared<FJsonObject>();
        Report->SetBoolField(TEXT("passed"),Error.IsEmpty());Report->SetStringField(TEXT("error"),Error);
        Report->SetBoolField(TEXT("frontend"),bFrontend);
        Report->SetArrayField(TEXT("checks"),Checks);Report->SetArrayField(TEXT("screenshots"),Shots);
        TArray<TSharedPtr<FJsonValue>> MissedRows;for(const FString& Name:Missed){MissedRows.Add(MakeShared<FJsonValueString>(Name));}
        Report->SetArrayField(TEXT("missed"),MissedRows);
        LDProbeReport::Publish(Report,FPaths::Combine(Output,bFrontend?TEXT("UICoverage-Frontend.json"):bClient?TEXT("UICoverage-Client.json"):TEXT("UICoverage-Match.json")));
        FPlatformMisc::RequestExit(false);
        return false;
    }
    static ULDCommandButton* FindButton(UUserWidget* Widget,FName Name)
    {
        return Widget&&Widget->WidgetTree?Cast<ULDCommandButton>(Widget->WidgetTree->FindWidget(Name)):nullptr;
    }
    // A product button pressed through its own click delegate; false while it is missing, hidden or disabled.
    static bool Click(UUserWidget* Widget,FName Name)
    {
        ULDCommandButton* Button=FindButton(Widget,Name);
        if(!Button||!Button->GetIsEnabled()||!Button->IsVisible()){return false;}
        Button->OnClicked.Broadcast();
        return true;
    }
    void ExerciseResearchPreset(ALDPlayerController& PC,ULDDevTestPanel& Panel)
    {
        auto* Picker=Cast<UComboBoxString>(Panel.GetWidgetFromName(TEXT("ResearchPresetPicker")));
        auto* Level=Cast<UEditableTextBox>(Panel.GetWidgetFromName(TEXT("ResearchLevel")));
        if(!Picker||!Level||!PC.GetPawn()){Check(false,TEXT("Research preset controls and owner body exist"));return;}
        int32 Index=INDEX_NONE;FString Path;
        for(int32 I=0;I<LDResearch::PresetSlots;++I)
        {
            const FString Candidate=FPaths::Combine(FPaths::ProjectSavedDir(),TEXT("ResearchWorkbench"),FString::Printf(TEXT("Preset%d.json"),I+1));
            if(!IFileManager::Get().FileExists(*Candidate)&&!IFileManager::Get().FileExists(*(Candidate+TEXT(".tmp"))))
            {Index=I;Path=Candidate;break;}
        }
        if(Index==INDEX_NONE){Check(false,TEXT("Preset exercise requires an unused slot; existing files are untouched"));return;}
        Picker->SetSelectedIndex(Index);
        const FString SavedLevel=Level->GetText().ToString();
        const FVector SavedPosition=PC.GetPawn()->GetActorLocation();
        Check(Click(&Panel,TEXT("ResearchTab2"))&&Click(&Panel,TEXT("ResearchRememberPlace"))
            &&Click(&Panel,TEXT("ResearchTab1"))&&Click(&Panel,TEXT("ResearchSavePreset")),
            TEXT("Real scene/build controls save a local preset"));
        FLDResearchBuild Recipe;FVector Position;FString Problem;
        const bool Loaded=LDResearch::Load(Index,PC.OwnerState.Growth.Progression.CatalogDigest.ToHex(),
            UWorld::RemovePIEPrefix(PC.GetWorld()->GetOutermost()->GetName()),Recipe,Position,Problem);
        Check(Loaded&&FString::FromInt(Recipe.Level)==SavedLevel&&Position.Equals(SavedPosition,.001)&&!Recipe.Cards.IsEmpty(),
            TEXT("The preset file persists the captured build and scene bookmark"),Problem);
        FLDResearchBuild Replaced;FVector ReplacedPosition;
        Check(Click(&Panel,TEXT("ResearchSavePreset"))&&LDResearch::Load(Index,
            PC.OwnerState.Growth.Progression.CatalogDigest.ToHex(),UWorld::RemovePIEPrefix(PC.GetWorld()->GetOutermost()->GetName()),
            Replaced,ReplacedPosition,Problem)&&LDResearch::SameBuild(Recipe,Replaced)&&ReplacedPosition.Equals(SavedPosition,.001),
            TEXT("Saving again safely replaces the probe-owned preset"),Problem);
        Level->SetText(FText::FromString(TEXT("0")));
        Check(Click(&Panel,TEXT("ResearchLoadPreset"))&&Level->GetText().ToString()==SavedLevel,
            TEXT("Loading restores the saved draft through the real control"));
        if(IFileManager::Get().FileExists(*Path))
        {Check(IFileManager::Get().Delete(*Path),TEXT("Only the probe-created preset file is removed"));}
    }
    void CheckResearchLayout(ULDDevTestPanel& Panel,const FString& Name)
    {
        const auto* Switcher=Cast<UWidgetSwitcher>(Panel.GetWidgetFromName(TEXT("ResearchPages")));
        const auto* Columns=Switcher?Cast<UPanelWidget>(Switcher->GetActiveWidget()):nullptr;
        const UWidget* Area=Panel.GetWidgetFromName(TEXT("ResearchPageArea"));
        if(!Columns||!Area){Check(false,TEXT("The research layout has an active page"));return;}
        const auto& PageGeometry=Area->GetCachedGeometry();
        const FVector2D PageMin=PageGeometry.LocalToAbsolute(FVector2D::ZeroVector);
        const FVector2D PageMax=PageGeometry.LocalToAbsolute(PageGeometry.GetLocalSize());
        TArray<FString> Outside;
        for(int32 I=0;I<Columns->GetChildrenCount();++I)
        {
            UWidget* Column=Columns->GetChildAt(I);const auto& CG=Column->GetCachedGeometry();
            const FVector2D A=CG.LocalToAbsolute(FVector2D::ZeroVector),B=CG.LocalToAbsolute(CG.GetLocalSize());
            const FVector2D Min(FMath::Max(PageMin.X,A.X)-1.,FMath::Max(PageMin.Y,A.Y)-1.);
            const FVector2D Max(FMath::Min(PageMax.X,B.X)+1.,FMath::Min(PageMax.Y,B.Y)+1.);
            TFunction<void(UWidget*)> Visit=[&](UWidget* Widget)
            {
                if(!Widget||!Widget->IsVisible()){return;}
                const auto& G=Widget->GetCachedGeometry();
                const FVector2D Start=G.LocalToAbsolute(FVector2D::ZeroVector),End=G.LocalToAbsolute(G.GetLocalSize());
                if(Start.X<Min.X||Start.Y<Min.Y||End.X>Max.X||End.Y>Max.Y)
                {Outside.AddUnique(FString::Printf(TEXT("%s: (%.1f,%.1f)-(%.1f,%.1f), column (%.1f,%.1f)-(%.1f,%.1f)"),
                    *Widget->GetName(),Start.X,Start.Y,End.X,End.Y,Min.X,Min.Y,Max.X,Max.Y));}
                if(auto* Container=Cast<UPanelWidget>(Widget))
                {for(int32 C=0;C<Container->GetChildrenCount();++C){Visit(Container->GetChildAt(C));}}
            };
            Visit(Column);
        }
        Check(Outside.IsEmpty(),TEXT("Research page contents fit both their column and page: ")+Name,FString::Join(Outside,TEXT(", ")));
    }
    bool Dev(ALDPlayerController& PC,ELDDevTestOp Op,int64 Amount,FName Definition=NAME_None)
    {
        ELDGrowthReason Reason=ELDGrowthReason::None;
        return PC.SubmitDevTest(Op,Amount,Reason,Definition,0,0)!=0;
    }
    static void Key(ALDPlayerController& PC,const FKey& InKey,bool bDown)
    {
        if(InKey.IsValid()){PC.InputKey(FInputKeyEventArgs(nullptr,FInputDeviceId::CreateFromInternalId(0),InKey,bDown?IE_Pressed:IE_Released,FPlatformTime::Cycles64()));}
    }
    void Resize(ALDPlayerController& PC,int32 InWidth,int32 InHeight)
    {
        if(InWidth==Width&&InHeight==Height){return;}
        Width=InWidth;Height=InHeight;
        PC.ConsoleCommand(FString::Printf(TEXT("r.SetRes %dx%dw"),Width,Height),true);
        Due=FMath::Max(Due,FPlatformTime::Seconds()+.8);
    }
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
    static const FLDPublicMatchView* Match(ALDPlayerController& PC)
    {
        const ALDGameState* GS=PC.GetWorld()?PC.GetWorld()->GetGameState<ALDGameState>():nullptr;
        return GS?&GS->PublicMatch:nullptr;
    }
    static bool InPhase(ALDPlayerController& PC,ELDMatchPhase Phase)
    {
        const FLDPublicMatchView* View=Match(PC);
        return View&&View->Phase==Phase;
    }
    // True once per page for each Id, at or after At seconds into the page: every product action fires exactly once.
    TSet<int32> Fired;
    bool Once(double Now,int32 Id,double At=0.)
    {
        if(Now-PageAt<At||Fired.Contains(Id)){return false;}
        Fired.Add(Id);return true;
    }
    // A page that waits with the stage clock running is waiting for the match's own schedule (a locker, the arena, the
    // dealer): the clock runs ten times faster meanwhile, which spends the same stage time the wait would have.
    // The arena's page when an arena is up and its page is still ahead (INDEX_NONE otherwise).
    int32 ArenaAhead(ALDPlayerController& PC) const
    {
        const FLDPublicMatchView* View=Match(PC);
        if(!View||FirstObjective(*View).Kind!=ELDObjectiveKind::Arena
            ||(FirstObjective(*View).Phase!=ELDObjectivePhase::Announced&&FirstObjective(*View).Phase!=ELDObjectivePhase::Open)){return INDEX_NONE;}
        const int32 Index=Pages.FindLastByPredicate([](const FPage& Planned){return Planned.Name==TEXT("Match_Arena");});
        return Index>Page?Index:INDEX_NONE;
    }
    void Hurry(ALDPlayerController& PC,double Now)
    {
        HurriedAt=Now;
        // An arena's whole life is field time: five seconds every half second ran through it while Match_Locker waited
        // for a locker. Tick moves the arena's page in front of the waiting one instead.
        if(ArenaAhead(PC)!=INDEX_NONE){return;}
        if(Once(Now,1000+int32((Now-PageAt)/.5),1.)){Dev(PC,ELDDevTestOp::AdvanceCountdown,5);}
    }
    // Waits Seconds after the page's first Enter call (a settle time for transitions and fades).
    bool Settled(double Now,double Seconds) const {return Now-PageAt>=Seconds;}

    void PlanFrontend()
    {
        // A fresh UserDir opens 怎么玩 by itself the first time the main menu shows.
        Pages.Add({TEXT("Front_HowTo"),[this](ALDPlayerController& PC,double Now){return PC.RootUI&&Settled(Now,3.);}});
        if(Wanted.Contains(TEXT("Front_HowTo")))
        {
            for(int32 I=1;I<6;++I)
            {
                Pages.Add({FString::Printf(TEXT("Front_HowTo%d"),I+1),[this,I](ALDPlayerController& PC,double Now)
                {
                    if(Once(Now,0)){Check(Click(PC.RootUI,*FString::Printf(TEXT("Lesson%d"),I)),TEXT("Lesson topic is selectable"));}
                    return Settled(Now,.5);
                }});
            }
        }
        Pages.Add({TEXT("Front_Menu"),[this](ALDPlayerController& PC,double Now)
            {if(Once(Now,0)){Click(PC.RootUI,TEXT("HowToBack"));}return Settled(Now,1.);}});
        Pages.Add({TEXT("Front_MenuHover"),[this](ALDPlayerController& PC,double Now)
            {
                ULDCommandButton* Start=FindButton(PC.RootUI,TEXT("Start"));
                if(Start&&Once(Now,0)){LDSlateProbeInput::Pointer(Start,EKeys::LeftMouseButton,false,false);}
                return Settled(Now,.6);
            }});
        Pages.Add({TEXT("Front_Codex"),[this](ALDPlayerController& PC,double Now){if(Once(Now,0)){Click(PC.RootUI,TEXT("ChainCodex"));}return Settled(Now,1.);}});
        // The codex with found chains: two keys this computer "found" (written to the fresh UserDir's codex slot), then reopened.
        Pages.Add({TEXT("Front_CodexFound"),[this](ALDPlayerController& PC,double Now)
            {
                if(Once(Now,0))
                {
                    Click(PC.RootUI,TEXT("ChainCodexBack"));
                    const auto Step=[](const TCHAR* Reaction){return LDChain::ReactionStep(Reaction).ToString();};
                    TArray<FLDChainCodexEntry> Entries;
                    const int64 At=FDateTime::UtcNow().ToUnixTimestamp();
                    LDChainCodex::Record(Entries,Step(TEXT("conduct"))+TEXT(">")+Step(TEXT("overload")),2,At-60);
                    LDChainCodex::Record(Entries,Step(TEXT("fog"))+TEXT(">")+Step(TEXT("melt"))+TEXT(">")+Step(TEXT("freeze")),3,At);
                    LDChainCodex::Save(Entries);
                }
                if(Once(Now,1,.4)){Click(PC.RootUI,TEXT("ChainCodex"));}
                return Settled(Now,1.4);
            }});
        // The start page holds text boxes, which must not restyle while shown: each size closes it, switches resolution and
        // text scale, then reopens it.
        for(int32 Index=0;Index<4;++Index)
        {
            FPage& Start=Pages.Add_GetRef({TEXT("Front_Start"),[this,Index](ALDPlayerController& PC,double Now)
            {
                if(Once(Now,0)){Click(PC.RootUI,TEXT("ChainCodexBack"));Click(PC.RootUI,TEXT("StartBack"));}
                if(Once(Now,4,.3)){Resize(PC,Combos[Index].W,Combos[Index].H);if(PC.Controls){PC.Controls->TextScale=Combos[Index].Text;}}
                if(Once(Now,2,1.2))
                {
                    if(auto* Name=Cast<UEditableTextBox>(PC.RootUI->WidgetTree->FindWidget(TEXT("PlayerName")))){Name->SetText(FText::FromString(TEXT("雾港街溜子")));}
                }
                if(Once(Now,1,1.5)){Click(PC.RootUI,TEXT("Start"));}
                if(Once(Now,3,1.8)){Click(PC.RootUI,TEXT("HostTab"));if(ULDCommandButton* Host=FindButton(PC.RootUI,TEXT("Host"))){Host->SetKeyboardFocus();}}
                if(Index==0&&Once(Now,5,2.2))
                {
                    Check(!FindButton(PC.RootUI,TEXT("StartAIFewer"))&&!FindButton(PC.RootUI,TEXT("StartAIMore")),
                        TEXT("The host page has no AI stepper: 创建房间 opens the room with the default AI count"));
                }
                return Settled(Now,2.8);
            }});
            Start.Only=Index;
            FPage& Join=Pages.Add_GetRef({TEXT("Front_Join"),[this](ALDPlayerController& PC,double Now)
            {
                if(Once(Now,0)){Click(PC.RootUI,TEXT("JoinTab"));}
                return Settled(Now,.6);
            }});
            Join.Only=Index;
        }
        Pages.Add({TEXT("Front_Exit"),[this](ALDPlayerController& PC,double Now)
            {
                if(Once(Now,0)){Click(PC.RootUI,TEXT("StartBack"));}
                if(Once(Now,1,.6)){Click(PC.RootUI,TEXT("Exit"));}
                return Settled(Now,1.4);
            }});
        AddSettings(TEXT("Front"),[](ALDPlayerController& PC){if(PC.RootUI){PC.RootUI->CloseTopModal();}return Click(PC.RootUI,TEXT("Settings"));});
    }
    // The six settings pages through their own tabs; Open opens the panel once.
    void AddSettings(const FString& Prefix,TFunction<bool(ALDPlayerController&)> Open)
    {
        static const TCHAR* Tabs[]={TEXT("TabDisplay"),TEXT("TabAudio"),TEXT("TabControls"),TEXT("TabCamera"),TEXT("TabInterface"),TEXT("TabEffects")};
        for(int32 Index=0;Index<6;++Index)
        {
            const FString Tab=Tabs[Index];
            Pages.Add({Prefix+TEXT("_Settings_")+Tab.RightChop(3),[this,Tab,Index,Open](ALDPlayerController& PC,double Now)
                {
                    if(Index==0&&Once(Now,0)){Open(PC);}
                    if(Once(Now,1,.5)){Click(PC.ControlsUI,*Tab);}
                    return PC.ControlsUI&&PC.ControlsUI->IsOpen()&&Settled(Now,1.2);
                }});
        }
    }
    // -LDUICoveragePages names only Match_Final and Match_Results pages: the match is not played for. The host starts
    // the match alone with its AI and skips the opening rest; the final pages then open the final field from the first
    // field (DEV OpenCapture), and without them the DEV DecideMatch op has the ordinary Close lock the result with the
    // host as champion; the results pages then run as planned.
    bool WantsOnlyResults() const
    {
        for(const FString& Prefix:Wanted){if(!Prefix.StartsWith(TEXT("Match_Results"))&&!Prefix.StartsWith(TEXT("Match_Final"))){return false;}}
        return !Wanted.IsEmpty();
    }
    bool WantsFinal() const
    {return Wanted.ContainsByPredicate([](const FString& Prefix){return Prefix.StartsWith(TEXT("Match_Final"));});}
    bool WaitForResult(ALDPlayerController& PC,double Now)
    {
        const auto* View=Match(PC);
        if(!View){return false;}
        if(View->Phase==ELDMatchPhase::Results){return true;}
        if(View->Timeline.bCountdownPaused)
        {
            if(Once(Now,0)){Dev(PC,ELDDevTestOp::SetCountdownPaused,0);}
            return false;
        }
        // DEV AdvanceCountdown moves both final timestamps. A direct run has almost no earlier field time
        // to borrow; never shift the published final start before the match start or the end before opening.
        if(!View->Showdown.bStarted||!Once(Now,100+int32((Now-PageAt)/3.),2.)){return false;}
        const int64 SafeMs=FMath::Min(View->Showdown.StartedAtMs-View->StartedAtMs,
            View->Showdown.EndsAtMs-FMath::Max(View->OpenAtMs,View->ServerNowMs)-1000);
        if(SafeMs>=1000){Dev(PC,ELDDevTestOp::AdvanceCountdown,SafeMs/1000);}
        return false;
    }
    void PlanDirectResults()
    {
        TArray<FPage> Direct;
        for(const FPage& Planned:Pages)
        {
            if(Planned.Name==TEXT("Match_RestOpening"))
            {
                Direct.Add({TEXT("Direct_Room"),[this](ALDPlayerController& PC,double Now)
                    {if(Once(Now,0)){PC.SetDemoAICount(6);}return Settled(Now,1.5);},10.,false});
                Direct.Add(Planned);
                Direct.Add({TEXT("Direct_Field"),[this](ALDPlayerController& PC,double Now)
                    {
                        if(Once(Now,0)){Dev(PC,ELDDevTestOp::SetCountdownPaused,0);HeldAt=-1.;}
                        const bool bField=InPhase(PC,ELDMatchPhase::Development)&&PC.OwnerState.LifePhase==ELDLifePhase::Alive;
                        if(!bField){if(Once(Now,100+int32((Now-PageAt)/3.),1.)){Dev(PC,ELDDevTestOp::SkipPreparation,0);}return false;}
                        // A max-level sample build, so the results have a build to show.
                        if(HeldAt<0.){HeldAt=Now;Dev(PC,ELDDevTestOp::ApplyBreakoutPreset,0,TEXT("breakout_reactor"));}
                        return Now-HeldAt>=2.;
                    },60.,false});
                if(WantsFinal()){continue;}
                Direct.Add({TEXT("Direct_Decide"),[this](ALDPlayerController& PC,double Now)
                    {
                        const bool bResults=InPhase(PC,ELDMatchPhase::Results);
                        if(!bResults&&Once(Now,100+int32((Now-PageAt)/3.),.5)){Dev(PC,ELDDevTestOp::DecideMatch,0);}
                        return bResults;
                    },30.,false});
            }
            else if(Planned.Name==TEXT("Lobby_Solo")||Planned.Name.StartsWith(TEXT("Match_Results"))
                ||(WantsFinal()&&Planned.Name.StartsWith(TEXT("Match_Final"))))
            {Direct.Add(Planned);}
        }
        Pages=MoveTemp(Direct);DealerPages.Reset();
    }
    void PlanArtPerformance()
    {
        Pages.RemoveAll([](const FPage& Planned)
            {return Planned.Name!=TEXT("Lobby_Solo")&&Planned.Name!=TEXT("Match_RestOpening");});
        Pages.Add({TEXT("Match_RestArtPerformance"),[this](ALDPlayerController& PC,double Now)
        {
            if (!PC.RootUI || !PC.HUDUI || !PC.GetPawn()) { return false; }
            const auto* Text=PC.HUDUI->WidgetTree->FindWidget<UTextBlock>(TEXT("ArtPerformanceText"));
            const UWidget* Panel=Text?Text->GetParent():nullptr;
            if (!Panel) { return false; }
            if (Once(Now,0))
            {
                Check(!Panel->IsVisible(),TEXT("Art performance is off by default"));
            }
            if (Once(Now,1,.5))
            {
                Check(PC.HUDUI->ToggleArtPerformance()&&Panel->IsVisible(),TEXT("Settings switch opens art performance"));
                auto* System=LoadObject<UNiagaraSystem>(nullptr,
                    TEXT("/Game/ThirdParty/CCBY/PotaVFX_Smoke/VFX/System/ColorSmoke/NS_SmokeGradient_Loop.NS_SmokeGradient_Loop"));
                if (System)
                {
                    ArtTestSmoke=UNiagaraFunctionLibrary::SpawnSystemAtLocation(&PC,System,PC.GetPawn()->GetActorLocation(),
                        FRotator::ZeroRotator,FVector(1.),false);
                }
                Check(ArtTestSmoke.IsValid(),TEXT("A real Niagara system is running in the visible test view"));
            }
            if (Once(Now,2,2.5))
            {
                const FString Value=Text->GetText().ToString();
                TArray<FString> Rows;
                Value.ParseIntoArrayLines(Rows);
                const auto HasPositiveCount=[](const FString& Row)
                {
                    for (TCHAR Ch:Row) { if (Ch>=TEXT('1')&&Ch<=TEXT('9')) { return true; } }
                    return false;
                };
                Check(Panel->IsVisible()&&!PC.RootUI->IsMenuOpen(),TEXT("Art performance remains visible while playing"));
                Check(Rows.Num()==3&&HasPositiveCount(Rows[0])&&HasPositiveCount(Rows[1])&&HasPositiveCount(Rows[2]),
                    TEXT("Rendered frame supplies DP, primitives and active Niagara particles"),Value);
            }
            if (Once(Now,3,3.))
            {
                Check(!PC.HUDUI->ToggleArtPerformance()&&!Panel->IsVisible(),TEXT("Settings switch hides art performance again"));
            }
            return Settled(Now,3.5);
        },15.,false});
    }

    // -LDUICoveragePages names only Match_Tether pages: 连体婴 fixed for the first field (DEV hotspot preset), the host alone
    // with its AI. The invulnerable host calls one AI beside it (DEV BringResearchAI, then holds it still) and is shot tied
    // (its own view: the rope, both status badges, the partner's name); once that rope lets go the host and that AI may not
    // tie again for the re-tie wait, so a second AI called to the same spot ties to the first and the host is shot watching
    // their rope as a third party.
    // -LDUICoveragePages names only Match_Fault pages: the host alone with its AI opens the first rest, the probe reports an
    // authority fault (the line carries LD_UI_COVERAGE_FORCED_FAULT so the capture script accepts it), the stopped-room
    // bumper with its leave button is shot, then the button is pressed through routed pointer input (its hit-test path) and
    // the room must let the host go.
    bool WantsOnlyFault() const
    {
        for(const FString& Prefix:Wanted){if(!Prefix.StartsWith(TEXT("Match_Fault"))){return false;}}
        return !Wanted.IsEmpty();
    }
    bool bFaultLeft=false;
    void PlanFault()
    {
        Pages.RemoveAll([](const FPage& Planned){return Planned.Name!=TEXT("Lobby_Solo")&&Planned.Name!=TEXT("Match_RestOpening");});
        Pages.Insert(FPage{TEXT("Fault_Room"),[this](ALDPlayerController& PC,double Now)
            {if(Once(Now,0)){PC.SetDemoAICount(2);}return Settled(Now,1.5);},10.,false},1);
        Pages.Add({TEXT("Match_Fault"),[this](ALDPlayerController& PC,double Now)
            {
                auto* Mode=PC.GetWorld()?PC.GetWorld()->GetAuthGameMode<ALDGameMode>():nullptr;
                if(Once(Now,0))
                {
                    Check(Mode&&Mode->ReportAuthorityFault(Mode->GetMatchContext(),TEXT("LD_UI_COVERAGE_FORCED_FAULT the UI coverage probe stops the room.")),
                        TEXT("The probe stops the room with an authority fault"));
                }
                ULDCommandButton* Leave=FindButton(PC.RootUI,TEXT("BumperLeave"));
                if(!InPhase(PC,ELDMatchPhase::Faulted)||!PC.RootUI||!PC.RootUI->IsBumperShown()||!Leave||!Leave->IsVisible()){return false;}
                if(!Settled(Now,2.)){return false;}
                Check(LDSlateProbeInput::Path(Leave).IsValid(),TEXT("The stopped room's leave button takes the pointer"),
                    LDSlateProbeInput::Describe(Leave));
                return true;
            },30.,false});
        Pages.Add({TEXT("Match_FaultLeave"),[this](ALDPlayerController& PC,double Now)
            {
                if(Once(Now,0))
                {
                    Check(LDSlateProbeInput::SendClick(FindButton(PC.RootUI,TEXT("BumperLeave"))),
                        TEXT("The leave button is pressed through routed pointer input"));
                }
                bFaultLeft=PC.bExplicitRoomLeave;
                return bFaultLeft;
            },15.,false});
    }
    bool WantsOnlyTether() const
    {
        for(const FString& Prefix:Wanted){if(!Prefix.StartsWith(TEXT("Match_Tether"))){return false;}}
        return !Wanted.IsEmpty();
    }
    FGuid TetherFirst;
    double FreeAt=-1.;
    TArray<FGuid> RivalAIs(ALDPlayerController& PC) const
    {
        TArray<FGuid> Out;
        if(const ALDGameState* GS=PC.GetWorld()->GetGameState<ALDGameState>())
        {for(const FLDLobbyMember& M:GS->DemoLobby.Members){if(M.Kind==ELDContenderKind::OpponentAI){Out.Add(M.ContenderId);}}}
        return Out;
    }
    void AIOp(ALDPlayerController& PC,ELDDevTestOp Op,int64 Amount,const FGuid& Target)
    {
        ELDGrowthReason Reason=ELDGrowthReason::None;
        PC.SubmitDevTest(Op,Amount,Reason,NAME_None,0,0,FVector::ZeroVector,FLDResearchBuild(),Target);
    }
    static void StepHost(ALDPlayerController& PC,const FVector& At)
    {
        ELDGrowthReason Reason=ELDGrowthReason::None;
        PC.SubmitDevTest(ELDDevTestOp::TeleportToCamera,0,Reason,NAME_None,0,0,At);
    }
    static FGuid OwnPartner(ALDPlayerController& PC)
    {
        const FLDPublicMatchView* View=Match(PC);
        return View?View->Daily.TetherPartner(PC.OwnerState.ContenderId):FGuid();
    }
    void PlanTether()
    {
        Pages.RemoveAll([](const FPage& Planned){return Planned.Name!=TEXT("Lobby_Solo");});
        Pages.Add({TEXT("Tether_Room"),[this](ALDPlayerController& PC,double Now)
            {if(Once(Now,0)){PC.SetDemoAICount(6);}return Settled(Now,1.5);},10.,false});
        Pages.Add({TEXT("Tether_Rest"),[this](ALDPlayerController& PC,double Now)
            {
                // The DEV preset op applies from the next match start and is refused in the lobby; the probe runs on the
                // host, so it sets the same preset on the authority before this match starts.
                if(Once(Now,0))
                {
                    if(auto* Mode=PC.GetWorld()->GetAuthGameMode<ALDGameMode>()){Mode->DevDailyPreset=ELDDailyModifier::Tether;}
                }
                if(Once(Now,1,.5)){PC.SetDemoReady(true);PC.StartDemoMatch();}
                if(InPhase(PC,ELDMatchPhase::Lobby)&&Once(Now,2,4.)){PC.StartDemoMatch();}
                return InPhase(PC,ELDMatchPhase::Rest)&&Settled(Now,2.);
            },60.,false});
        Pages.Add({TEXT("Tether_Field"),[this](ALDPlayerController& PC,double Now)
            {
                if(Once(Now,0)){HeldAt=-1.;}
                const FLDPublicMatchView* View=Match(PC);
                const bool bField=InPhase(PC,ELDMatchPhase::Development)&&PC.OwnerState.LifePhase==ELDLifePhase::Alive;
                if(!bField){if(Once(Now,100+int32((Now-PageAt)/3.),1.)){Dev(PC,ELDDevTestOp::SkipPreparation,0);}return false;}
                if(HeldAt<0.){HeldAt=Now;if(PC.RootUI){PC.RootUI->CloseTopModal();PC.RootUI->CloseTopPanel();}}
                // One DEV command in flight at a time: invulnerable, then the stage clock held (bodies go on).
                if(Now-HeldAt>=.3&&Once(Now,1)){Dev(PC,ELDDevTestOp::SetInvulnerable,1);}
                if(Now-HeldAt>=1.5&&Once(Now,2)){Dev(PC,ELDDevTestOp::SetCountdownPaused,1);}
                // An open plaza on L_Demo's west side: the spawn spot varies, and a kerb or hedge between two bodies hides
                // one end (and with it the rope) from the host.
                if(Now-HeldAt>=2.5&&Once(Now,4)){StepHost(PC,FVector(-10421,633,452));}
                ULDWorkshop* Ring=PC.HUDUI?PC.HUDUI->Workshop.Get():nullptr;
                if(Ring&&Ring->IsOpen()&&Once(Now,3,.5)){PC.HUDUI->ToggleWorkshop();}
                // Past the spawn protection, with the hotspot running.
                return View&&View->Daily.Has(ELDDailyModifier::Tether)&&Now-HeldAt>=5.;
            },90.,false});
        Pages.Add({TEXT("Match_TetherOwn"),[this](ALDPlayerController& PC,double Now)
            {
                const TArray<FGuid> AIs=RivalAIs(PC);
                if(AIs.IsEmpty()){return false;}
                if(Once(Now,0)){HeldAt=-1.;}
                if(!OwnPartner(PC).IsValid())
                {
                    // Called 2.5 m ahead of the host (again every few seconds until the rope forms), then held still.
                    for(int32 Try=0;Try<8;++Try){if(Once(Now,10+Try,Try*3.)){AIOp(PC,ELDDevTestOp::BringResearchAI,0,AIs[0]);}}
                    return false;
                }
                if(HeldAt<0.){HeldAt=Now;TetherFirst=OwnPartner(PC);}
                if(Once(Now,1)){AIOp(PC,ELDDevTestOp::SetResearchAIPaused,1,TetherFirst);}
                if(Now-HeldAt>=.6&&Once(Now,2)){AIOp(PC,ELDDevTestOp::SetResearchAIPaused,1,TetherFirst);}
                return Now-HeldAt>=1.2;
            },40.});
        Pages.Add({TEXT("Match_TetherThird"),[this](ALDPlayerController& PC,double Now)
            {
                TArray<FGuid> AIs=RivalAIs(PC);
                AIs.Remove(TetherFirst);
                const FLDPublicMatchView* View=Match(PC);
                if(AIs.IsEmpty()||!View){return false;}
                if(Once(Now,0)){HeldAt=-1.;FreeAt=-1.;}
                // The host's own rope lets go first. In its re-tie wait the host steps 2 m back (the first AI's spot is
                // taken, so a call lands beside the host instead), then the second AI is called: it stands closer to the
                // first AI than to the host, so those two are tied and the host watches.
                if(OwnPartner(PC).IsValid()&&HeldAt<0.){FreeAt=-1.;return false;}
                if(FreeAt<0.){FreeAt=Now;}
                const FGuid Called=AIs[0];
                const FLDDailyTetherView* Watched=View->Daily.Tethers.FindByPredicate([&PC,&Called](const FLDDailyTetherView& Tie)
                    {return Tie.PartnerOf(Called).IsValid()&&!Tie.PartnerOf(PC.OwnerState.ContenderId).IsValid();});
                if(!Watched)
                {
                    // Any side step keeps the call 2 m from the first AI and 2.5 m from the host; three directions are
                    // tried in case one is not floor.
                    const FVector Steps[3]={FVector(-200,0,0),FVector(0,200,0),FVector(0,-200,0)};
                    for(int32 Try=0;Try<3;++Try)
                    {
                        const APawn* Own=PC.GetPawn();
                        if(Own&&Now-FreeAt>=Try*3.&&Once(Now,20+Try)){StepHost(PC,Own->GetActorLocation()+Steps[Try]+FVector(0,0,120));}
                        if(Now-FreeAt>=.8+Try*3.&&Once(Now,10+Try)){AIOp(PC,ELDDevTestOp::BringResearchAI,0,Called);}
                    }
                    return false;
                }
                if(HeldAt<0.){HeldAt=Now;}
                if(Once(Now,1)){AIOp(PC,ELDDevTestOp::SetResearchAIPaused,1,Called);}
                if(Now-HeldAt>=.5&&Once(Now,2)){AIOp(PC,ELDDevTestOp::SetResearchAIPaused,1,Called);}
                return Now-HeldAt>=1.;
            },60.});
    }

    void PlanMatch()
    {
        Pages.Add({TEXT("Lobby_Solo"),[this](ALDPlayerController& PC,double Now){return PC.RootUI&&InPhase(PC,ELDMatchPhase::Lobby)&&Settled(Now,4.);}});
        // With the guest client (CaptureUICoverage.ps1 starts one): the host's view while the guest is not ready (cannot
        // start, with the reason), then once it is (can start); the room is filled to eight around the two humans, and the
        // guest plays the match too (its own views: the network warning, the contested mini flag).
        Pages.Add({TEXT("Lobby_HostWait"),[this](ALDPlayerController& PC,double Now)
            {if(Once(Now,0)){PC.SetDemoAICount(2);}return Guests(PC)==1&&!GuestReady(PC)&&Settled(Now,3.);},120.});
        Pages.Add({TEXT("Lobby_HostCanStart"),[this](ALDPlayerController& PC,double Now)
            {return Guests(PC)==1&&GuestReady(PC)&&Settled(Now,1.);},90.});
        Pages.Add({TEXT("Lobby_Full"),[this](ALDPlayerController& PC,double Now)
            {
                if(Once(Now,0)){PC.SetDemoAICount(6);}
                return Guests(PC)==1&&GuestReady(PC)&&Settled(Now,2.5);
            },90.});
        // The Host's room address eye: open shows the full IP:Port and the room code, closed again the masked address.
        Pages.Add({TEXT("Lobby_AddressShown"),[this](ALDPlayerController& PC,double Now)
            {
                if(Once(Now,0)){Check(Click(PC.RootUI,TEXT("ToggleShowAddress")),TEXT("The Host's room address eye opens"));}
                return Settled(Now,.6);
            },10.});
        Pages.Add({TEXT("Lobby_AddressHidden"),[this](ALDPlayerController& PC,double Now)
            {
                if(Once(Now,0)){Check(Click(PC.RootUI,TEXT("ToggleShowAddress")),TEXT("The Host's room address eye closes"));}
                return Settled(Now,.6);
            },10.});
        Pages.Add({TEXT("Lobby_Rules"),[this](ALDPlayerController& PC,double Now)
            {if(Once(Now,0)){Click(PC.RootUI,TEXT("LobbyRules"));}return PC.RootUI&&PC.RootUI->IsRulesOpen()&&Settled(Now,.6);},10.});
        Pages.Add({TEXT("Lobby_Close"),[this](ALDPlayerController& PC,double Now)
            {
                if(Once(Now,0)){Click(PC.RootUI,TEXT("RulesBack"));}
                if(Once(Now,1,.4)){Click(PC.RootUI,TEXT("LeaveRoom"));}
                return PC.RootUI&&!PC.RootUI->IsRulesOpen()&&Settled(Now,1.);
            },10.});
        Pages.Add({TEXT("Lobby_ButtonPressed"),[this](ALDPlayerController& PC,double Now)
            {
                if(Once(Now,0)){Click(PC.RootUI,TEXT("CancelLeave"));}
                if(Once(Now,1,.4)){LDSlateProbeInput::Pointer(FindButton(PC.RootUI,TEXT("LobbyBuildBlueprint")),EKeys::LeftMouseButton,true,false);}
                return Settled(Now,1.);
            },10.,false});
        Pages.Add({TEXT("Lobby_Blueprint"),[this](ALDPlayerController& PC,double Now)
            {
                if(Once(Now,0)){LDSlateProbeInput::Pointer(FindButton(PC.RootUI,TEXT("LobbyBuildBlueprint")),EKeys::LeftMouseButton,false,true);}
                // The button's own click if the routed release did not open the viewer.
                if(Once(Now,1,.5)&&PC.BuildBlueprints&&!PC.BuildBlueprints->IsViewerOpen()){Click(PC.RootUI,TEXT("LobbyBuildBlueprint"));}
                return Settled(Now,1.6);
            }});
        AddSettings(TEXT("Lobby"),[](ALDPlayerController& PC)
            {if(PC.RootUI){PC.RootUI->CloseTopModal();PC.RootUI->CloseTopPanel();}return Click(PC.RootUI,TEXT("LobbySettings"));});
        Pages.Add({TEXT("Match_RestOpening"),[this](ALDPlayerController& PC,double Now)
            {
                if(Once(Now,0)&&PC.RootUI){PC.RootUI->CloseTopModal();PC.RootUI->CloseTopPanel();}
                // No fixed hotspot: the opening rest's planning window opens on the hotspot vote stage, which this page shows.
                if(Once(Now,3,.2)){Dev(PC,ELDDevTestOp::SetDailyPreset,0);}
                if(Once(Now,1,.5)){PC.SetDemoReady(true);PC.StartDemoMatch();}
                if(InPhase(PC,ELDMatchPhase::Lobby)&&Once(Now,2,4.)){PC.StartDemoMatch();}
                return InPhase(PC,ELDMatchPhase::Rest)&&Settled(Now,8.)&&PC.RootUI&&!PC.RootUI->IsBumperShown();
            },60.});
        // The Workshop key during the open vote: the build page replaces the band; only the vote chip stays by the score clock.
        Pages.Add({TEXT("Match_VoteChip"),[this](ALDPlayerController& PC,double Now)
            {
                ULDWorkshop* Ring=PC.HUDUI?PC.HUDUI->Workshop.Get():nullptr;
                if(Ring&&!Ring->IsOpen()&&Once(Now,0)){PC.HUDUI->ToggleWorkshop();}
                return Ring&&Ring->IsOpen()&&Settled(Now,1.);
            }});
        // The key again while the vote is open: back to the band across the top centre, three cards side by side.
        Pages.Add({TEXT("Match_VoteClosed"),[this](ALDPlayerController& PC,double Now)
            {
                ULDWorkshop* Ring=PC.HUDUI?PC.HUDUI->Workshop.Get():nullptr;
                if(Ring&&Ring->IsOpen()&&Once(Now,0)){PC.HUDUI->ToggleWorkshop();}
                return Ring&&!Ring->IsOpen()&&Settled(Now,1.);
            }});
        if(Wanted.Contains(TEXT("Match_VoteInput")))
        {
            Pages.Add({TEXT("Match_VoteInput"),[this](ALDPlayerController& PC,double Now)
            {
                auto* HUD=PC.HUDUI.Get();
                const auto* State=PC.GetWorld()->GetGameState<ALDGameState>();
                if(!HUD||!State||!PC.Controls||!HUD->Workshop){return false;}
                const auto* Progression=PC.ReadOwnProgression();
                const auto* Ballot=State->PublicMatch.Daily.Ballots.FindByPredicate([&PC](const FLDDailyBallotView& B)
                    {return B.Contender==PC.OwnerState.ContenderId;});
                if(Once(Now,0))
                {
                    Check(Progression&&Progression->bHasCardOffer,TEXT("Vote starts with an unclaimed batch"));
                    if(Progression){BeforeVoteOffer=Progression->CardOffer.OfferId;}
                    for(int32 I:{0,1})
                    {Check(HUD->HandleContextualKeyPress(PC.BindingKey(LDControlActions::Picks()[I]),false,false,false),TEXT("Ballot and repeated key are consumed"));}
                    return false;
                }
                if(!Ballot||!Progression){return false;}
                if(Ballot->Choice==0&&HUD->Workshop->IsOpen()&&Once(Now,1,.5))
                {bReopenedVote=Click(HUD,TEXT("HUDRevote"));Check(bReopenedVote,TEXT("The vote chip reopens the ballot"));return false;}
                if(Ballot->Choice==0&&bReopenedVote&&!HUD->Workshop->IsOpen()&&Once(Now,2,1.5))
                {Check(Click(HUD,TEXT("HUDDailyVote2")),TEXT("A different ballot can be cast explicitly"));return false;}
                if(!Fired.Contains(2)||!Settled(Now,2.5)){return false;}
                Check(Ballot->Choice==2,TEXT("The published ballot reflects the explicit change"),FString::FromInt(Ballot->Choice));
                Check(bReopenedVote&&BeforeVoteOffer.IsValid()&&Progression->bHasCardOffer&&BeforeVoteOffer==Progression->CardOffer.OfferId,TEXT("Voting never consumes a card"));
                return true;
            },12.});
        }
        if (Wanted.Num()==1 && Wanted[0]==TEXT("Match_RestArtPerformance"))
        {
            PlanArtPerformance();
            return;
        }
        if(!Wanted.IsEmpty()&&!Wanted.ContainsByPredicate([](const FString& P){return !P.StartsWith(TEXT("Match_Research"));}))
        {
            Pages.Add({TEXT("Research_Field"),[this](ALDPlayerController& PC,double Now)
            {
                if(InPhase(PC,ELDMatchPhase::Rest)&&Once(Now,100+int32((Now-PageAt)/3.))){Dev(PC,ELDDevTestOp::SkipPreparation,0);}
                if(!InPhase(PC,ELDMatchPhase::Development)){return false;}
                if(Once(Now,0)){HeldAt=Now;Dev(PC,ELDDevTestOp::ApplyBreakoutPreset,0,TEXT("breakout_blood_bull"));}
                if(Now-HeldAt>1.&&Once(Now,1)){Dev(PC,ELDDevTestOp::SetCountdownPaused,1);}
                return Now-HeldAt>3.;
            },60.,false});
            for(int32 I=0;I<6;++I)
            {
                Pages.Add({FString::Printf(TEXT("Match_Research%d"),I),[this,I](ALDPlayerController& PC,double Now)
                {
                    if(!PC.HUDUI||!PC.HUDUI->DevTestPanel){return false;}
                    auto* Panel=PC.HUDUI->DevTestPanel.Get();
                    if(Once(Now,0))
                    {
                        if(!Panel->IsPanelOpen()){PC.ToggleDevTestMenu();}
                        Check(Click(Panel,FName(*FString::Printf(TEXT("ResearchTab%d"),I))),TEXT("The workflow tab is an enabled production button"));
                    }
                    if(I==1&&Once(Now,1,.5)){Check(Click(Panel,TEXT("ResearchReadBuild")),TEXT("The draft reads the real owner recipe"));}
                    if(I==1&&Once(Now,5,1.)){ExerciseResearchPreset(PC,*Panel);}
                    if(I==3&&Once(Now,5,.3)){Dev(PC,ELDDevTestOp::SetResearchSpeed,200);}
                    if(I==3&&Once(Now,6,.8))
                    {
                        Check(FMath::IsNearlyEqual(PC.GetWorld()->GetWorldSettings()->TimeDilation,2.f),TEXT("Research speed changes the real simulation"));
                        Dev(PC,ELDDevTestOp::SetResearchSpeed,100);
                    }
                    if(I==3&&Once(Now,7,1.3))
                    {Check(FMath::IsNearlyEqual(PC.GetWorld()->GetWorldSettings()->TimeDilation,1.f),TEXT("Simulation speed can be restored while running"));}
                    if(I==4&&Once(Now,5,.5))
                    {
                        if(auto* Mode=PC.GetWorld()->GetAuthGameMode<ALDGameMode>())
                        {
                            for(const auto& Member:Mode->ReadLobby().Members)
                            {
                                if(Member.Kind==ELDContenderKind::OpponentAI)
                                {ResearchAI=Cast<ALDOpponentController>(Mode->FindContenderController(Member.ContenderId));break;}
                            }
                        }
                        Check(ResearchAI.IsValid()&&Click(Panel,TEXT("ResearchPauseAI")),TEXT("The AI pause control targets a registered native opponent"));
                    }
                    if(I==4&&Once(Now,6,1.))
                    {
                        const auto* AI=ResearchAI.Get();
                        Check(AI&&AI->IsResearchPaused()&&!AI->Navigation->IsAuthorityActive(),TEXT("Pausing cancels the AI's authoritative orders"));
                        if(AI){const auto& T=AI->GetRequestTally();ResearchOrders=T.Orders;ResearchActions=T.Actions;ResearchBuilds=T.Builds;}
                    }
                    if(I==4&&Once(Now,7,2.5))
                    {
                        const auto* AI=ResearchAI.Get();
                        Check(AI&&AI->IsResearchPaused()&&AI->GetRequestTally().Orders==ResearchOrders
                            &&AI->GetRequestTally().Actions==ResearchActions&&AI->GetRequestTally().Builds==ResearchBuilds,
                            TEXT("A paused AI submits no new movement, combat or build decisions"));
                        Check(Click(Panel,TEXT("ResearchResumeAI")),TEXT("The AI resume control is enabled"));
                    }
                    if(I==4&&Once(Now,8,3.))
                    {Check(ResearchAI.IsValid()&&!ResearchAI->IsResearchPaused(),TEXT("Resuming releases the native AI decision loop"));}
                    if(I==5&&Once(Now,2,.5)){Click(Panel,TEXT("ResearchBaseline"));}
                    if(I==5&&Once(Now,3,2.5)){Click(Panel,TEXT("ResearchTrialA"));}
                    if(I==5&&Once(Now,4,4.5)){Click(Panel,TEXT("ResearchTrialB"));}
                    return Panel->IsPanelOpen()&&Settled(Now,I==5?7.:I==4?4.:2.);
                },20.});
            }
            return;
        }
        for(int32 Reference=0;Reference<2;++Reference)
        {
            Pages.Add({Reference==0?TEXT("Match_BuildElements"):TEXT("Match_BuildReactions"),[this,Reference](ALDPlayerController& PC,double Now)
                {
                    ULDWorkshop* Workshop=PC.HUDUI?PC.HUDUI->Workshop.Get():nullptr;
                    if(!Workshop){return false;}
                    if(!Workshop->IsOpen()&&Once(Now,0)){PC.HUDUI->ToggleWorkshop();}
                    Workshop->PinHover(ULDWorkshop::EHit::Rules,INDEX_NONE,Reference);
                    return Workshop->IsOpen()&&Settled(Now,1.);
                }});
        }
        Pages.Add({TEXT("Match_RestRingClosed"),[this](ALDPlayerController& PC,double Now)
            {
                ULDWorkshop* Ring=PC.HUDUI?PC.HUDUI->Workshop.Get():nullptr;
                if(Ring){Ring->PinHover(ULDWorkshop::EHit::None,INDEX_NONE,INDEX_NONE);}
                if(Ring&&Ring->IsOpen()&&Once(Now,0)){PC.HUDUI->ToggleWorkshop();}
                return Settled(Now,1.);
            }});
        // The Lobby's seat portraits (SourceData/UI/lobby_seat_N.png): eight UI-free shots of the host's own body in the
        // opening rest, each held at a different still of the basketball clips (ULDHumanoidVisualComponent::HoldPose)
        // and seen from a different side, from above so the plain floor is the whole backdrop, through the DEV art-capture
        // camera. Scripts/MakeLobbySeats.py cuts them out and paints each seat's jersey colour.
        struct FSeatPose{const TCHAR* Clip;float Time;float Yaw;bool bBall;};
        // Basketball stills keep the ball in hand; the personality stills (hooper/Quaternius) carry none, so it is hidden.
        static const FSeatPose SeatPoses[8]={
            {TEXT("Hooper_Idle"),0.f,-14.f,true},
            {TEXT("Quaternius/Hooper/QN_Idle_FoldArms_Loop"),1.f,16.f,false},
            {TEXT("KB_043_AA_Basketball_PlayerA_Between_The_Legs_Type01_Loop"),.4f,-24.f,true},
            {TEXT("Quaternius/Hooper/QN_Dance_Loop"),.4f,10.f,false},
            {TEXT("KB_149_AA_Basketball_PlayerA_Free_Throw_LH"),.5f,-8.f,true},
            {TEXT("Quaternius/Hooper/QN_Idle_TalkingPhone_Loop"),1.2f,20.f,false},
            {TEXT("Quaternius/Hooper/QN_Yes"),1.f,-18.f,false},
            {TEXT("Quaternius/Hooper/QN_Sword_Idle"),.7f,12.f,false}};
        for(int32 Seat=0;Seat<8;++Seat)
        {
            FPage& Shot=Pages.Add_GetRef({FString::Printf(TEXT("Ref_Seat%d"),Seat+1),[this,Seat](ALDPlayerController& PC,double Now)
            {
                if(Once(Now,0))
                {
                    Resize(PC,1920,1080);
                    // The rest's clock stands still while the portraits are shot; Match_StageCount lets it run again.
                    if(Seat==0){Dev(PC,ELDDevTestOp::SetCountdownPaused,1);}
                    ALDCharacter* Pick=Cast<ALDCharacter>(PC.GetPawn());
                    if(!Pick){return true;}
                    // The body stands alone: every other body is hidden until
                    // Ref_LineupEnd. The camera stands on the side whose far side is open floor, not a wall.
                    for(TActorIterator<AActor> It(PC.GetWorld());It;++It)
                    {
                        // Rivals, their observed stand-ins and the training dummies alike: whatever wears a skeleton.
                        if(*It!=Pick&&!It->IsHidden()&&It->FindComponentByClass<USkeletalMeshComponent>()){It->SetActorHiddenInGame(true);HiddenBodies.Add(*It);}
                    }
                    FVector Side=FVector::ForwardVector;
                    {
                        const FVector Chest=Pick->GetActorLocation();
                        double Best=-1.;
                        for(int32 Step=0;Step<12;++Step)
                        {
                            const FVector Try=FRotator(0.f,Step*30.f,0.f).Vector();
                            FHitResult Hit;FCollisionQueryParams Params;Params.AddIgnoredActor(Pick);
                            const bool bHit=PC.GetWorld()->LineTraceSingleByChannel(Hit,Chest,Chest-Try*1400.f,ECC_Visibility,Params);
                            const double Open=bHit?Hit.Distance:1400.;
                            if(Open>Best){Best=Open;Side=Try;}
                        }
                    }
                    const FSeatPose& Pose=SeatPoses[Seat];
                    Pick->SetActorRotation(FRotator(0.f,Side.Rotation().Yaw-Pose.Yaw,0.f));
                    const FString Path=FString::Printf(TEXT("/Game/Lockdown/Art/Characters/hooper/%s.%s"),Pose.Clip,*FPaths::GetCleanFilename(Pose.Clip));
                    if(auto* Visual=Pick->FindComponentByClass<ULDHumanoidVisualComponent>())
                    {
                        if(UAnimSequence* Still=LoadObject<UAnimSequence>(nullptr,*Path)){Visual->HoldPose(Still,Pose.Time,!Pose.bBall);PosedBody=Pick;}
                    }
                    const FVector Foot=Pick->GetActorLocation()-FVector(0,0,90.f);
                    const FVector Eye=Foot+Side*560.f+FVector(0,0,380.f);
                    FActorSpawnParameters Spawn;Spawn.ObjectFlags|=RF_Transient;
                    if(!LineupCamera.IsValid()){LineupCamera=PC.GetWorld()->SpawnActor<ACameraActor>(Spawn);}
                    if(ACameraActor* Cam=LineupCamera.Get())
                    {
                        Cam->SetActorLocationAndRotation(Eye,(Foot+FVector(0,0,112.f)-Eye).Rotation());
                        Cam->GetCameraComponent()->SetFieldOfView(24.f);Cam->GetCameraComponent()->bConstrainAspectRatio=false;
                        PC.SetDevArtCaptureCamera(Cam);
                    }
                    if(PC.RootUI&&PC.RootUI->GetVisibility()!=ESlateVisibility::Hidden){RootShown=PC.RootUI->GetVisibility();PC.RootUI->SetVisibility(ESlateVisibility::Hidden);}
                    if(PC.HUDUI&&PC.HUDUI->GetVisibility()!=ESlateVisibility::Hidden){HudShown=PC.HUDUI->GetVisibility();PC.HUDUI->SetVisibility(ESlateVisibility::Hidden);}
                }
                return Settled(Now,1.5);
            },10.});
            Shot.Only=0;
        }
        Pages.Add({TEXT("Ref_LineupEnd"),[this](ALDPlayerController& PC,double Now)
            {
                if(Once(Now,0))
                {
                    PC.SetDevArtCaptureCamera(nullptr);
                    if(ALDCharacter* Body=PosedBody.Get())
                    {
                        if(auto* Visual=Body->FindComponentByClass<ULDHumanoidVisualComponent>()){Visual->HoldPose(nullptr,0.f);}
                    }
                    for(const TWeakObjectPtr<AActor>& Body:HiddenBodies){if(Body.IsValid()){Body->SetActorHiddenInGame(false);}}
                    HiddenBodies.Reset();
                    if(PC.RootUI){PC.RootUI->SetVisibility(RootShown);}
                    if(PC.HUDUI){PC.HUDUI->SetVisibility(HudShown);}
                }
                return Settled(Now,.5);
            },10.,false});
        // Leaving the opening rest: the return countdown (one size, it lasts seconds) and the stage title card, held at a
        // fixed age for the shots and released by Match_Field.
        {
            FPage& Count=Pages.Add_GetRef({TEXT("Match_StageCount"),[this](ALDPlayerController& PC,double Now)
            {
                // The opening rest runs out by itself (REST.OpeningBuildSec): its own last seconds are the countdown. The wait is
            // up to the whole 57 s build when the pages before it ran fast (a -LDUICoveragePages run), plus the countdown.
                if(Once(Now,0)){Resize(PC,1920,1080);StageBase=PC.HUDUI?PC.HUDUI->MomentStageAt():-1.;Dev(PC,ELDDevTestOp::SetCountdownPaused,0);}
                ULDWorkshop* Ring=PC.HUDUI?PC.HUDUI->Workshop.Get():nullptr;
                if(Ring&&Ring->IsOpen()&&Once(Now,3,.3)){PC.HUDUI->ToggleWorkshop();}
                return PC.HUDUI&&PC.HUDUI->HasStageCount()&&Settled(Now,.6);
            },70.});
            Count.Only=0;
        }
        Pages.Add({TEXT("Match_StageCard"),[this](ALDPlayerController& PC,double Now)
            {
                if(!PC.HUDUI){return false;}
                if(Once(Now,0)){KillSeenAt=-1.;}
                // Past its natural end the rest is skipped by the DEV op, which enters the field at once.
                if(Once(Now,5,12.)&&PC.HUDUI->MomentStageAt()==StageBase){Dev(PC,ELDDevTestOp::SkipPreparation,0);}
                if(PC.HUDUI->MomentStageAt()==StageBase){return false;}
                if(KillSeenAt<0.){KillSeenAt=Now;PC.HUDUI->FreezeMoments(.5f);}
                return Now-KillSeenAt>=.3;
            },30.});
        Pages.Add({TEXT("Match_Field"),[this](ALDPlayerController& PC,double Now)
            {
                if(Once(Now,0)&&PC.HUDUI){PC.HUDUI->FreezeMoments(-1.f);}
                ULDWorkshop* Ring=PC.HUDUI?PC.HUDUI->Workshop.Get():nullptr;
                if(Ring&&Ring->IsOpen()&&Once(Now,3,5.)){PC.HUDUI->ToggleWorkshop();}
                return InPhase(PC,ELDMatchPhase::Development)&&Settled(Now,7.);
            },45.});
        // The build page's stats tab in the field (PV-03): every attribute with its sources, the attack row's waterfall pinned.
        Pages.Add({TEXT("Match_FieldStats"),[this](ALDPlayerController& PC,double Now)
            {
                ULDWorkshop* Workshop=PC.HUDUI?PC.HUDUI->Workshop.Get():nullptr;
                if(!Workshop){return false;}
                if(!Workshop->IsOpen()&&Once(Now,0)){PC.HUDUI->ToggleWorkshop();}
                if(Workshop->IsOpen()&&Once(Now,1,.5)){Workshop->ProbeClick(ULDWorkshop::EHit::Tab,INDEX_NONE,int32(ULDWorkshop::ETab::Stats));}
                // Row 3 is 攻击力 (生存 holds 生命, 回血, 抗性).
                if(Workshop->IsOpen()&&Once(Now,2,1.)){Workshop->ProbeClick(ULDWorkshop::EHit::Sheet,INDEX_NONE,3);}
                return Workshop->IsOpen()&&Settled(Now,2.);
            },20.});
        // A real death: the level-1 host, not invulnerable, stands in DEV ownerless fire and miasma at its feet until it
        // falls; open the build page on the first death, leave it closed on the second.
        const auto Burn=[this](ALDPlayerController& PC,double Now,int32 First)
        {
            for(int32 Try=0;Try<30;++Try)
            {
                if(Once(Now,First+Try,.5+Try*2.)){Dev(PC,ELDDevTestOp::SpawnGroundState,Try%2==0?int64(ELDGroundStateKind::Fire):int64(ELDGroundStateKind::Miasma));}
            }
        };
        Pages.Add({TEXT("Match_DeathBuild"),[this,Burn](ALDPlayerController& PC,double Now)
            {
                // The stage clock holds through both deaths (the field sites after them still need the field); the
                // first field site page lets it run again.
                if(Once(Now,99)){Dev(PC,ELDDevTestOp::SetCountdownPaused,1);}
                ULDWorkshop* Ring=PC.HUDUI?PC.HUDUI->Workshop.Get():nullptr;
                if(PC.OwnerState.LifePhase==ELDLifePhase::Dead)
                {
                    if(Ring&&!Ring->IsOpen()&&Once(Now,40)){PC.HUDUI->ToggleWorkshop();}
                    if(!Ring||!Ring->IsOpen()){return false;}
                    if(Once(Now,41)){Ring->ShowTab(ULDWorkshop::ETab::Offers);}
                    if(Now-DeadAt>=.5&&Once(Now,42))
                    {
                        Check(!Ring->View().Batches.IsEmpty(),TEXT("Death build has a pending offer"));
                        Check(Click(PC.HUDUI,TEXT("HUDSpawnChoice2")),TEXT("The second spawn can be clicked alongside the build"));
                    }
                    if(Now-DeadAt<1.){return false;}
                    Check(PC.OwnerState.Pacing.SpawnChosen==1,TEXT("The server selected the second spawn while building"));
                    return true;
                }
                DeadAt=Now;
                Burn(PC,Now,0);
                return false;
            },75.});
        Pages.Add({TEXT("Match_Death"),[this,Burn](ALDPlayerController& PC,double Now)
            {
                ULDWorkshop* Ring=PC.HUDUI?PC.HUDUI->Workshop.Get():nullptr;
                if(PC.OwnerState.LifePhase==ELDLifePhase::Alive){bSecondLife=true;}
                if(!bSecondLife){return false;}
                if(PC.OwnerState.LifePhase==ELDLifePhase::Dead)
                {
                    if(Ring&&Ring->IsOpen()&&Once(Now,40)){PC.HUDUI->ToggleWorkshop();}
                    return Ring&&!Ring->IsOpen()&&Now-DeadAt>=.8;
                }
                DeadAt=Now;
                Burn(PC,Now,100);
                return false;
            },120.});
        Pages.Add({TEXT("Match_Respawned"),[this](ALDPlayerController& PC,double Now)
            {
                if(PC.OwnerState.LifePhase!=ELDLifePhase::Alive){HeldAt=-1.;return false;}
                // One DEV command is in flight at a time: the preset follows the first by its own delay.
                if(HeldAt<0.){HeldAt=Now;Dev(PC,ELDDevTestOp::SetInvulnerable,1);}
                if(Now-HeldAt>=1.5&&Once(Now,2)){Dev(PC,ELDDevTestOp::ApplyBreakoutPreset,0,TEXT("breakout_element_loop"));}
                ULDWorkshop* Ring=PC.HUDUI?PC.HUDUI->Workshop.Get():nullptr;
                if(Ring&&Ring->IsOpen()&&Now-HeldAt>=3.5&&Once(Now,3)){PC.HUDUI->ToggleWorkshop();}
                return Now-HeldAt>=6.;
            },90.});
        // Field sites as they are: the host waits for one to exist (the airdrop, the mid-field objective, a delivery
        // locker), holds the stage clock, jumps beside it (DEV teleport) and is shot standing there.
        const auto FieldSite=[this](const TCHAR* Name,TFunction<bool(const FLDPublicMatchView&,FVector&)> Find,double Timeout,bool bInside=false)
        {
            Pages.Add({Name,[this,Find,bInside](ALDPlayerController& PC,double Now)
            {
                const FLDPublicMatchView* View=Match(PC);
                if(Once(Now,0)){Dev(PC,ELDDevTestOp::SetCountdownPaused,0);HeldAt=-1.;}
                FVector Site=FVector::ZeroVector;
                if(!View||(View->Phase!=ELDMatchPhase::Development&&View->Phase!=ELDMatchPhase::CaptureOpen)){return false;}
                if(!Find(*View,Site)){if(HeldAt<0.){Hurry(PC,Now);}return false;}
                // Inside: the host stands in the site itself with the stage clock running, so the site's own progress (a
                // flag's spray, a locker's opening) is on screen; the shot is then one size, taken while it runs.
                if(HeldAt<0.){HeldAt=Now;if(bInside){Resize(PC,1920,1080);}else{Dev(PC,ELDDevTestOp::SetCountdownPaused,1);}}
                static const FVector Beside[]={FVector(-330,0,0),FVector(0,330,0),FVector(240,230,0)};
                static const FVector Within[]={FVector(-60,0,0),FVector(0,70,0),FVector(60,40,0)};
                const FVector* Sides=bInside?Within:Beside;
                for(int32 Try=0;Try<3;++Try)
                {
                    if(Now-HeldAt>=.6+Try*1.&&Once(Now,1+Try))
                    {
                        const APawn* Self=PC.GetPawn();
                        if(Self&&FVector::Dist2D(Self->GetActorLocation(),Site)<(bInside?110.:420.)){break;}
                        ELDGrowthReason Reason=ELDGrowthReason::None;
                        PC.SubmitDevTest(ELDDevTestOp::TeleportToCamera,0,Reason,NAME_None,0,0,Site+Sides[Try]+FVector(0,0,120));
                    }
                }
                return Now-HeldAt>=(bInside?2.6:5.);
            },Timeout});
            if(bInside){Pages.Last().Only=0;}
        };
        DealerEarliest=Pages.Num();
        // The skill card of the Q slot: the HUD is told the pointer is over the slot (its DEV hover widget; the OS cursor
        // stays where it is), then with Alt held for the formula; the next page lets both go.
        Pages.Add({TEXT("Match_SkillHover"),[this](ALDPlayerController& PC,double Now)
            {
                UWidget* Slot=PC.HUDUI&&PC.HUDUI->WidgetTree?PC.HUDUI->WidgetTree->FindWidget(TEXT("HUDActionQ")):nullptr;
                if(!Slot){return false;}
                // A full build first, so Q is a learned skill whose formula has attribute terms to colour.
                if(Once(Now,0)){HeldAt=Now;Dev(PC,ELDDevTestOp::ApplyBreakoutPreset,0,TEXT("breakout_blood_bull"));}
                if(Now-HeldAt<1.5){return false;}
                if(Once(Now,1)){PC.HUDUI->ProbeHover(Slot);}
                return Settled(Now,1.2);
            },15.});
        Pages.Add({TEXT("Match_SkillHoverAlt"),[this](ALDPlayerController& PC,double Now)
            {
                if(Once(Now,0)){Key(PC,EKeys::LeftAlt,true);}
                return Settled(Now,1.2);
            },15.});
        Pages.Add({TEXT("Match_SkillHoverEnd"),[this](ALDPlayerController& PC,double Now)
            {
                if(Once(Now,0)){Key(PC,EKeys::LeftAlt,false);if(PC.HUDUI){PC.HUDUI->ProbeHover(nullptr);}}
                return Settled(Now,.6);
            },10.,false});
        // A crowded fight with statuses on every side: the invulnerable host jumps into the middle of the nearest camp and
        // strikes one member (the camp answers), then lays a puddle, a fire and a miasma under the crowd, so the camp members
        // and the own body carry elements, burns and control; the pointer then rests on one camp member (its full label)
        // while the others stay unfocused.
        Pages.Add({TEXT("Match_Crowd"),[this](ALDPlayerController& PC,double Now)
            {
                if(Once(Now,0)){HeldAt=-1.;}
                const APawn* Self=PC.GetPawn();
                if(!Self||!PC.Navigation||!InPhase(PC,ELDMatchPhase::Development)){return false;}
                const ALDCharacter* Nearest=nullptr;double Best=TNumericLimits<double>::Max();
                for(TActorIterator<ALDCampMemberCharacter> It(PC.GetWorld());It;++It)
                {
                    if(It->IsHidden()){continue;}
                    const double Distance=FVector::DistSquared2D(It->GetActorLocation(),Self->GetActorLocation());
                    if(Distance<Best){Best=Distance;Nearest=*It;}
                }
                if(!Nearest){return false;}
                // The camp's middle: its members within reach of the nearest one.
                FVector Middle=FVector::ZeroVector;int32 Members=0;
                for(TActorIterator<ALDCampMemberCharacter> It(PC.GetWorld());It;++It)
                {
                    if(!It->IsHidden()&&FVector::Dist2D(It->GetActorLocation(),Nearest->GetActorLocation())<700.){Middle+=It->GetActorLocation();++Members;}
                }
                Middle/=FMath::Max(1,Members);
                if(HeldAt<0.)
                {
                    if(FVector::Dist2D(Self->GetActorLocation(),Middle)<=420.){HeldAt=Now;return false;}
                    // The middle itself may hold no standable surface (a camp prop): the next tries step around it.
                    static const FVector Around[]={FVector(60,0,0),FVector(0,160,0),FVector(-160,0,0),FVector(0,-160,0),FVector(240,0,0),FVector(0,260,0)};
                    for(int32 Try=0;Try<UE_ARRAY_COUNT(Around);++Try)
                    {
                        if(Once(Now,1+Try,.2+Try*1.5))
                        {
                            ELDGrowthReason Reason=ELDGrowthReason::None;
                            PC.SubmitDevTest(ELDDevTestOp::TeleportToCamera,0,Reason,NAME_None,0,0,Middle+Around[Try]+FVector(0,0,120));
                        }
                    }
                    return false;
                }
                FVector2D Screen;
                const bool bOnScreen=PC.ProjectWorldLocationToScreen(Nearest->GetActorLocation(),Screen);
                if(Once(Now,10)&&bOnScreen){PC.Navigation->DevSetPointer(Screen);PC.Navigation->ClickMove();}
                // One DEV command in flight at a time: each follows the last by its own delay.
                if(Now-HeldAt>=1.f&&Once(Now,11)){Dev(PC,ELDDevTestOp::SpawnGroundState,int64(ELDGroundStateKind::Puddle));}
                if(Now-HeldAt>=2.2f&&Once(Now,12)){Dev(PC,ELDDevTestOp::SpawnGroundState,int64(ELDGroundStateKind::Fire));}
                if(Now-HeldAt>=3.4f&&Once(Now,13)){Dev(PC,ELDDevTestOp::SpawnGroundState,int64(ELDGroundStateKind::Miasma));}
                if(Now-HeldAt>=4.6&&bOnScreen){PC.Navigation->DevSetPointer(Screen);}
                return Now-HeldAt>=5.4;
            },60.});
        Pages.Add({TEXT("Match_CrowdEnd"),[this](ALDPlayerController& PC,double Now)
            {
                if(Once(Now,0))
                {
                    HeldAt=-1.;
                    if(PC.Navigation){PC.Navigation->DevSetPointer(TOptional<FVector2D>());}
                    Dev(PC,ELDDevTestOp::ClearGroundStates,0);
                }
                return Settled(Now,1.);
            },10.,false});
        FieldSite(TEXT("Match_Airdrop"),[](const FLDPublicMatchView& View,FVector& Site)
            {Site=View.Airdrop.PositionCm;return View.Airdrop.Phase==ELDAirdropPhase::Announced||View.Airdrop.Phase==ELDAirdropPhase::Landed;},40.);
        FieldSite(TEXT("Match_Objective"),[](const FLDPublicMatchView& View,FVector& Site)
            {Site=FirstObjective(View).CentreCm;return FirstObjective(View).Phase==ELDObjectivePhase::Announced||FirstObjective(View).Phase==ELDObjectivePhase::Open;},70.);
        // The open flag: the host steps inside (DEV teleport) while the guest client does the same, so the flag is
        // contested; the guest leaves again a few seconds later and the host's own spray runs.
        {
            FPage& Contested=Pages.Add_GetRef({TEXT("Match_FlagContested"),[this](ALDPlayerController& PC,double Now)
            {
                const FLDPublicMatchView* View=Match(PC);
                if(Once(Now,0)){Dev(PC,ELDDevTestOp::SetCountdownPaused,0);HeldAt=-1.;Resize(PC,1920,1080);}
                if(!View||FirstObjective(*View).Kind!=ELDObjectiveKind::MiniFlag||FirstObjective(*View).Phase!=ELDObjectivePhase::Open){return false;}
                if(HeldAt<0.){HeldAt=Now;}
                static const FVector Within[]={FVector(-60,0,0),FVector(0,70,0),FVector(60,40,0)};
                for(int32 Try=0;Try<3;++Try)
                {
                    if(Now-HeldAt>=.2+Try*1.&&Once(Now,1+Try))
                    {
                        const APawn* Self=PC.GetPawn();
                        if(Self&&FVector::Dist2D(Self->GetActorLocation(),FirstObjective(*View).CentreCm)<110.){break;}
                        ELDGrowthReason Reason=ELDGrowthReason::None;
                        PC.SubmitDevTest(ELDDevTestOp::TeleportToCamera,0,Reason,NAME_None,0,0,FirstObjective(*View).CentreCm+Within[Try]+FVector(0,0,120));
                    }
                }
                return FirstObjective(*View).bContested&&Now-HeldAt>=1.2;
            },45.});
            Contested.Only=0;
            FPage& Spray=Pages.Add_GetRef({TEXT("Match_FlagSpray"),[this](ALDPlayerController& PC,double Now)
            {
                const FLDPublicMatchView* View=Match(PC);
                if(Once(Now,0)){Resize(PC,1920,1080);}
                if(!View||FirstObjective(*View).Phase!=ELDObjectivePhase::Open){return false;}
                // The DEV teleport may have set the host on a prop top inside the flag with no route back to the field: the
                // body unstuck moves it out after 5 s (LD_BODY_UNSTUCK reason=NoRoute), often as the guest leaves. Back
                // inside, once a second, at another point of the flag's ring.
                const APawn* Self=PC.GetPawn();
                const int32 Try=int32(Now-PageAt);
                if(Self&&FVector::Dist2D(Self->GetActorLocation(),FirstObjective(*View).CentreCm)>=150.&&Once(Now,10+Try))
                {
                    const double Angle=.7+Try*2.4;
                    ELDGrowthReason Reason=ELDGrowthReason::None;
                    PC.SubmitDevTest(ELDDevTestOp::TeleportToCamera,0,Reason,NAME_None,0,0,
                        FirstObjective(*View).CentreCm+FVector(FMath::Cos(Angle)*110.,FMath::Sin(Angle)*110.,120.));
                }
                return !FirstObjective(*View).bContested&&FirstObjective(*View).SprayMs>=900;
            },30.});
            Spray.Only=0;
        }
        // A real own kill: the max-level, invulnerable host jumps beside the nearest rival (DEV teleport) and right-clicks it
        // through the ordinary pointer order until the authority's kill reaches the HUD; the K.O. moment is then held at a
        // fixed age for the shots and released by the next page.
        Pages.Add({TEXT("Match_Kill"),[this](ALDPlayerController& PC,double Now)
            {
                if(!PC.HUDUI||!PC.Navigation){return false;}
                if(Once(Now,0))
                {
                    KillBase=PC.HUDUI->MomentKillAt();KillSeenAt=-1.;
                    // One hit decides it: a DEV attack-damage term (P2 points), removed again by Match_KillEnd.
                    ELDGrowthReason Reason=ELDGrowthReason::None;
                    PC.SubmitDevTest(ELDDevTestOp::SetAttribute,150000,Reason,NAME_None,0,uint8(ELDDemoBonusStat::ADFlat));
                }
                if(PC.HUDUI->MomentKillAt()!=KillBase)
                {
                    if(KillSeenAt<0.){KillSeenAt=Now;PC.HUDUI->FreezeMoments(.45f);PC.Navigation->DevSetPointer(TOptional<FVector2D>());}
                    return Now-KillSeenAt>=.4;
                }
                const APawn* Self=PC.GetPawn();
                if(!Self){return false;}
                for(int32 Try=0;Try<50;++Try)
                {
                    if(!Once(Now,1+Try,1.+Try*1.2)){continue;}
                    const ALDCharacter* Rival=nullptr;double Best=TNumericLimits<double>::Max();
                    for(TActorIterator<ALDCharacter> It(PC.GetWorld());It;++It)
                    {
                        if(*It==Self||!It->GetController()||It->IsA<ALDCampMemberCharacter>()||It->IsHidden()){continue;}
                        const double Distance=FVector::DistSquared(It->GetActorLocation(),Self->GetActorLocation());
                        if(Distance<Best){Best=Distance;Rival=*It;}
                    }
                    // Never a DEV teleport in a rest (the game's DevTeleport faults a room there): only in the field.
                    if(!Rival||!InPhase(PC,ELDMatchPhase::Development)){continue;}
                    if(Best>FMath::Square(320.))
                    {
                        ELDGrowthReason Reason=ELDGrowthReason::None;
                        PC.SubmitDevTest(ELDDevTestOp::TeleportToCamera,0,Reason,NAME_None,0,0,Rival->GetActorLocation()+FVector(140,0,0));
                        continue;
                    }
                    FVector2D Screen;
                    if(PC.ProjectWorldLocationToScreen(Rival->GetActorLocation(),Screen)){PC.Navigation->DevSetPointer(Screen);PC.Navigation->ClickMove();}
                }
                return false;
            },75.});
        Pages.Add({TEXT("Match_KillEnd"),[this](ALDPlayerController& PC,double Now)
            {
                if(Once(Now,0))
                {
                    if(PC.HUDUI){PC.HUDUI->FreezeMoments(-1.f);}
                    if(PC.Navigation){PC.Navigation->DevSetPointer(TOptional<FVector2D>());}
                    ELDGrowthReason Reason=ELDGrowthReason::None;
                    PC.SubmitDevTest(ELDDevTestOp::SetAttribute,0,Reason,NAME_None,0,uint8(ELDDemoBonusStat::ADFlat));
                }
                return Settled(Now,1.5);
            },10.,false});
        // The first mid rest as it really runs: each step is waited for, then the stage clock is held (DEV pause; bodies
        // go on) while its sizes are shot, and let go by the next page.
        const auto RestStep=[this](const TCHAR* Name,ELDRestStep Step,double Hold,double Timeout)
        {
            Pages.Add({Name,[this,Step,Hold](ALDPlayerController& PC,double Now)
            {
                const FLDPublicMatchView* View=Match(PC);
                if(Once(Now,0)){Dev(PC,ELDDevTestOp::SetCountdownPaused,0);HeldAt=-1.;}
                // Waiting for this step is waiting for the stage clock: jump it. The stage before keeps its last second
                // and ends through its ordinary boundary, so the step shot is the one a full-length stage reaches.
                const int32 Try=int32((Now-PageAt)/2.);
                if(!View){return false;}
                if(View->Phase!=ELDMatchPhase::Rest||View->Timeline.Step!=Step)
                {
                    if(Once(Now,100+Try,1.)){Dev(PC,ELDDevTestOp::AdvanceCountdown,3600);}
                    return false;
                }
                if(HeldAt<0.){HeldAt=Now;}
                if(Now-HeldAt>=Hold&&Once(Now,1)){Dev(PC,ELDDevTestOp::SetCountdownPaused,1);}
                return Now-HeldAt>=Hold+.8;
            },Timeout});
        };
        RestStep(TEXT("Match_R1Build"),ELDRestStep::Build,1.5,240.);
        RestStep(TEXT("Match_R1Return"),ELDRestStep::Return,.3,30.);
        // The second field: the arena (its objective) and the first delivery locker that is out, each waited for with the
        // stage clock running, then the host standing at the arena and inside the locker's reach while it opens.
        Pages.Add({TEXT("Match_Field2"),[this](ALDPlayerController& PC,double Now)
            {
                if(Once(Now,0)){Dev(PC,ELDDevTestOp::SetCountdownPaused,0);HeldAt=-1.;}
                // The dash slot is shot cooling: its sweep and countdown must read over the icon and its badges.
                // Try the dash once a second in the field until its slot cools.
                const FLDCombatEntryView* Dash=PC.CombatView.Entries.FindByPredicate([](const FLDCombatEntryView& Entry)
                    {return Entry.Entry==ELDCombatEntry::Dash;});
                int64 NowMs=0;
                if(Dash&&PC.ReadDemoAuthorityTimeMs(NowMs)&&Dash->ReadyAtMs>NowMs+500)
                {
                    if(HeldAt<0.){HeldAt=Now;if(PC.Navigation){PC.Navigation->DevSetPointer(TOptional<FVector2D>());}}
                    return Now-HeldAt>=.3;
                }
                if(InPhase(PC,ELDMatchPhase::Development)&&Once(Now,10+int32(Now-PageAt)))
                {
                    int32 Width=0,Height=0;PC.GetViewportSize(Width,Height);
                    if(PC.Navigation&&Width>0){PC.Navigation->DevSetPointer(FVector2D(Width*.5+220.,Height*.5));}
                    PC.ActivateCombatEntry(ELDCombatEntry::Dash);
                }
                return false;
            },60.,false});
        // The own personal commission (D3): assigned at the second field's camp-marker reveal. The page waits for it with the
        // stage clock running, then holds the clock and shoots the minimap's commission strip and the camps' plates and arrow.
        Pages.Add({TEXT("Match_Commission"),[this](ALDPlayerController& PC,double Now)
            {
                if(Once(Now,0))
                {
                    Dev(PC,ELDDevTestOp::SetCountdownPaused,0);HeldAt=-1.;
                    if(PC.Navigation){PC.Navigation->DevSetPointer(TOptional<FVector2D>());}
                }
                if(!InPhase(PC,ELDMatchPhase::Development)||!PC.OwnerState.Pacing.Commission.IsOpen()){return false;}
                if(HeldAt<0.){HeldAt=Now;Dev(PC,ELDDevTestOp::SetCountdownPaused,1);}
                return Now-HeldAt>=1.5;
            },45.});
        FieldSite(TEXT("Match_Locker"),[](const FLDPublicMatchView& View,FVector& Site)
            {if(View.Lockers.IsEmpty()){return false;}Site=View.Lockers[0].PositionCm;return true;},85.,true);
        FieldSite(TEXT("Match_Arena"),[](const FLDPublicMatchView& View,FVector& Site)
            {Site=FirstObjective(View).CentreCm;return FirstObjective(View).Kind==ELDObjectiveKind::Arena&&(FirstObjective(View).Phase==ELDObjectivePhase::Announced||FirstObjective(View).Phase==ELDObjectivePhase::Open);},110.);
        // The second-hand dealer: the match plans its time and camp (ALDGameMode::GetPeddler; anywhere from the end of the
        // first field to the third, out for about a minute), so its three pages are not at a fixed place: Tick puts them
        // in front of the next page as soon as it is out in a field (after the host's preset). The host jumps beside its
        // camp, is shot with it, beats it (the DEV attack term again) and is shot with the three-pick it pays; the last
        // page hands the stage clock back as it was.
        DealerPages.Add({TEXT("Match_Peddler"),[this](ALDPlayerController& PC,double Now)
            {
                if(Once(Now,0)){HeldAt=-1.;}
                const auto* Mode=PC.GetWorld()->GetAuthGameMode<ALDGameMode>();
                const auto* Registry=PC.GetWorld()->GetSubsystem<ULDMapRegistry>();
                if(!Mode||!Registry||!Mode->GetPeddler().bSpawned||Mode->GetPeddler().bGone||!InPhase(PC,ELDMatchPhase::Development)){return false;}
                const FLDMapBinding* Camp=Registry->Resolve(Mode->GetPeddler().CampAnchor,Registry->Generation);
                if(!Camp){return false;}
                DealerSite=Camp->Position;
                if(HeldAt<0.){HeldAt=Now;Dev(PC,ELDDevTestOp::SetCountdownPaused,1);}
                static const FVector Beside[]={FVector(-300,0,0),FVector(0,300,0),FVector(220,-220,0)};
                for(int32 Try=0;Try<3;++Try)
                {
                    if(Now-HeldAt>=.6+Try*1.&&Once(Now,1+Try))
                    {
                        const APawn* Self=PC.GetPawn();
                        if(Self&&FVector::Dist2D(Self->GetActorLocation(),DealerSite)<420.){break;}
                        ELDGrowthReason Reason=ELDGrowthReason::None;
                        PC.SubmitDevTest(ELDDevTestOp::TeleportToCamera,0,Reason,NAME_None,0,0,DealerSite+Beside[Try]+FVector(0,0,120));
                    }
                }
                return Now-HeldAt>=4.5;
            },30.});
        DealerPages.Add({TEXT("Match_PeddlerReward"),[this](ALDPlayerController& PC,double Now)
            {
                const auto* Mode=PC.GetWorld()->GetAuthGameMode<ALDGameMode>();
                if(!Mode||!Mode->Camps||!PC.Navigation){return false;}
                if(Once(Now,0))
                {
                    HeldAt=-1.;
                    ELDGrowthReason Reason=ELDGrowthReason::None;
                    PC.SubmitDevTest(ELDDevTestOp::SetAttribute,150000,Reason,NAME_None,0,uint8(ELDDemoBonusStat::ADFlat));
                }
                // The dealer's own body (the camp director's dealer life), not whichever camp member stands nearest its camp:
                // the camp's own members and the next camps stand there too, so the nearest one was often not the dealer and
                // there was always one. Once clicked and its life is over, it is beaten (or its time ran out).
                ALDCharacter* Dealer=nullptr;
                if(Mode->Camps->IsPeddlerAlive()
                    &&Mode->ResolveBody(Mode->GetMatchContext(),Mode->Camps->GetPeddlerBody(),Dealer)!=ELDCommitReject::None){Dealer=nullptr;}
                // Only a dealer this page clicked counts: without one the page times out and is reported as missed.
                if(!Dealer&&bDealerClicked)
                {
                    if(HeldAt<0.){HeldAt=Now;PC.Navigation->DevSetPointer(TOptional<FVector2D>());}
                    return Now-HeldAt>=2.5;
                }
                const APawn* Self=PC.GetPawn();
                for(int32 Try=0;Try<25;++Try)
                {
                    if(!Once(Now,1+Try,1.+Try*1.2)||!Dealer||!Self){continue;}
                    // The dealer walks its rounds: a host left out of reach jumps beside it again (field only, as Match_Kill).
                    // Each try another side: one side can have no standable surface under it (the teleport is refused).
                    if(FVector::Dist2D(Self->GetActorLocation(),Dealer->GetActorLocation())>320.)
                    {
                        if(InPhase(PC,ELDMatchPhase::Development))
                        {
                            static const FVector Around[]={FVector(140,0,0),FVector(0,140,0),FVector(-140,0,0),FVector(0,-140,0),FVector::ZeroVector};
                            ELDGrowthReason Reason=ELDGrowthReason::None;
                            PC.SubmitDevTest(ELDDevTestOp::TeleportToCamera,0,Reason,NAME_None,0,0,
                                Dealer->GetActorLocation()+Around[Try%UE_ARRAY_COUNT(Around)]+FVector(0,0,120));
                        }
                        continue;
                    }
                    FVector2D Screen;
                    if(PC.ProjectWorldLocationToScreen(Dealer->GetActorLocation(),Screen))
                    {bDealerClicked=true;PC.Navigation->DevSetPointer(Screen);PC.Navigation->ClickMove();}
                }
                return false;
            },45.});
        DealerPages.Add({TEXT("Match_PeddlerEnd"),[this](ALDPlayerController& PC,double Now)
            {
                if(Once(Now,0))
                {
                    if(PC.Navigation){PC.Navigation->DevSetPointer(TOptional<FVector2D>());}
                    ELDGrowthReason Reason=ELDGrowthReason::None;
                    PC.SubmitDevTest(ELDDevTestOp::SetAttribute,0,Reason,NAME_None,0,uint8(ELDDemoBonusStat::ADFlat));
                }
                // The stage clock as the interrupted pages had it.
                if(Once(Now,1,.6)){Dev(PC,ELDDevTestOp::SetCountdownPaused,bDealerClockHeld?1:0);}
                return Settled(Now,1.4);
            },10.,false});
        // Where the dealer may still be to come: the clock runs until it is out (Tick then inserts its pages) or its time
        // has passed.
        Pages.Add({TEXT("Match_PeddlerWait"),[this](ALDPlayerController& PC,double Now)
            {
                if(bDealerInserted){return true;}
                if(Once(Now,0)){Dev(PC,ELDDevTestOp::SetCountdownPaused,0);}
                const auto* Mode=PC.GetWorld()->GetAuthGameMode<ALDGameMode>();
                // A dealer whose placement stayed blocked through its window never comes out: past its leave time there
                // is nothing to wait for, and hurrying on ran the clock through the final.
                const bool bThere=Mode&&(Mode->GetPeddler().bGone||DealerOut(PC)
                    ||(!Mode->GetPeddler().bSpawned&&Mode->GetFieldNowMs()>=Mode->GetPeddler().LeaveT));
                if(!bThere){Hurry(PC,Now);}
                return bThere;
            },240.,false});
        // Back in the field the stage clock is held again, so the next rest does not arrive under the pages below.
        Pages.Add({TEXT("Match_Scoreboard"),[this](ALDPlayerController& PC,double Now)
            {
                if(Once(Now,0)){Dev(PC,ELDDevTestOp::SetCountdownPaused,0);HeldAt=-1.;}
                if(!InPhase(PC,ELDMatchPhase::Development)&&!Settled(Now,60.)){return false;}
                if(HeldAt<0.){HeldAt=Now;}
                if(Now-HeldAt>=2.&&Once(Now,1)){Dev(PC,ELDDevTestOp::SetCountdownPaused,1);Key(PC,PC.BindingKey(TEXT("Scoreboard")),true);}
                return Now-HeldAt>=3.;
            },90.});
        Pages.Add({TEXT("Match_Menu"),[this](ALDPlayerController& PC,double Now)
            {
                if(Once(Now,0)){Key(PC,PC.BindingKey(TEXT("Scoreboard")),false);if(PC.RootUI&&!PC.RootUI->IsMenuOpen()){PC.RootUI->ToggleMenu();}}
                return Settled(Now,.8);
            }});
        // The menu's rule reference, opened on the current phase's tab.
        Pages.Add({TEXT("Match_MenuRules"),[this](ALDPlayerController& PC,double Now)
            {
                if(Once(Now,0)){Click(PC.RootUI,TEXT("MatchRules"));}
                return Settled(Now,.8);
            }});
        // The rule reference's 元素 and 元素反应 tables (the menu and the panel opened first when a page runs alone).
        Pages.Add({TEXT("Match_MenuRulesElements"),[this](ALDPlayerController& PC,double Now)
            {
                if(Once(Now,0)&&PC.RootUI&&!PC.RootUI->IsMenuOpen()){PC.RootUI->ToggleMenu();}
                if(Once(Now,1,.2)&&PC.RootUI&&!PC.RootUI->IsRulesOpen()){Click(PC.RootUI,TEXT("MatchRules"));}
                if(Once(Now,2,.4)){Click(PC.RootUI,TEXT("RulesTab3"));}
                return Settled(Now,1.2);
            }});
        Pages.Add({TEXT("Match_MenuRulesReactions"),[this](ALDPlayerController& PC,double Now)
            {
                if(Once(Now,0)&&PC.RootUI&&!PC.RootUI->IsMenuOpen()){PC.RootUI->ToggleMenu();}
                if(Once(Now,1,.2)&&PC.RootUI&&!PC.RootUI->IsRulesOpen()){Click(PC.RootUI,TEXT("MatchRules"));}
                if(Once(Now,2,.4)){Click(PC.RootUI,TEXT("RulesTab4"));}
                return Settled(Now,1.2);
            }});
        Pages.Add({TEXT("Match_MenuPressed"),[this](ALDPlayerController& PC,double Now)
            {
                if(Once(Now,2)){Click(PC.RootUI,TEXT("MatchRules"));}
                if(Once(Now,0,.3)){LDSlateProbeInput::Pointer(FindButton(PC.RootUI,TEXT("LeaveMatch")),EKeys::LeftMouseButton,true,false);}
                return Settled(Now,.6);
            },10.,false});
        Pages.Add({TEXT("Match_MenuLeave"),[this](ALDPlayerController& PC,double Now)
            {
                if(Once(Now,0)){LDSlateProbeInput::Pointer(FindButton(PC.RootUI,TEXT("LeaveMatch")),EKeys::LeftMouseButton,false,true);}
                // The row's own click as well, in case the routed release did not reach it (opening the confirmation twice is one).
                if(Once(Now,1,.4)){Click(PC.RootUI,TEXT("LeaveMatch"));}
                return Settled(Now,1.2);
            }});
        AddSettings(TEXT("Match"),[](ALDPlayerController& PC)
            {
                if(PC.RootUI){PC.RootUI->CloseTopModal();}
                if(PC.RootUI&&!PC.RootUI->IsMenuOpen()){PC.RootUI->ToggleMenu();}
                return Click(PC.RootUI,TEXT("MatchSettings"));
            });
        // The final's opening while the turf is still locked: the steps under the turf bar.
        Pages.Add({TEXT("Match_FinalOpening"),[this](ALDPlayerController& PC,double Now)
            {
                if(Once(Now,0)&&PC.RootUI){PC.RootUI->CloseTopModal();PC.RootUI->CloseTopPanel();if(PC.RootUI->IsMenuOpen()){PC.RootUI->ToggleMenu();}}
                if(Once(Now,9)){Dev(PC,ELDDevTestOp::SetCountdownPaused,0);}
                if(InPhase(PC,ELDMatchPhase::Development)&&Match(PC)&&!Match(PC)->Showdown.bStarted&&Once(Now,10,1.)){Dev(PC,ELDDevTestOp::OpenCapture,0);}
                // The shot is taken while the turf is still locked (the opening's steps show only then).
                const FLDPublicMatchView* View=Match(PC);
                const bool bLocked=View&&View->Showdown.bStarted&&View->TurfRadiusCm>0&&View->CircleState==ELDCircleState::NotOpen;
                if(!bLocked){HeldAt=-1.;return false;}
                if(HeldAt<0.){HeldAt=Now;}
                return Now-HeldAt>=.4;
            },120.});
        Pages.Add({TEXT("Match_Final"),[this](ALDPlayerController& PC,double Now)
            {
                if(Once(Now,0)&&PC.RootUI){PC.RootUI->CloseTopModal();PC.RootUI->CloseTopPanel();if(PC.RootUI->IsMenuOpen()){PC.RootUI->ToggleMenu();}}
                if(Once(Now,9)){Dev(PC,ELDDevTestOp::SetCountdownPaused,0);}
                // One request; a second one while the queued opening is pending is refused (StaleContext) and toasts.
                if(InPhase(PC,ELDMatchPhase::Development)&&Match(PC)&&!Match(PC)->Showdown.bStarted&&Once(Now,10,1.)){Dev(PC,ELDDevTestOp::OpenCapture,0);}
                return InPhase(PC,ELDMatchPhase::CaptureOpen)&&Settled(Now,10.);
            },120.});
        // The final with the wave's emblem out (carried or on the ground): the objective bar's emblem line and its clock.
        Pages.Add({TEXT("Match_FinalEmblem"),[this](ALDPlayerController& PC,double Now)
            {
                const FLDPublicMatchView* View=Match(PC);
                if(!View||View->Phase!=ELDMatchPhase::CaptureOpen||View->Emblems.IsEmpty()){HeldAt=-1.;return false;}
                if(HeldAt<0.){HeldAt=Now;}
                return Now-HeldAt>=.6;
            },120.});
        if(Wanted.Contains(TEXT("Match_FinalDeath")))
        {
            Pages.Add({TEXT("Match_FinalDeath"),[this](ALDPlayerController& PC,double Now)
            {
                if(Once(Now,0)){Dev(PC,ELDDevTestOp::SetInvulnerable,0);}
                if(Once(Now,1,1.)){Dev(PC,ELDDevTestOp::KillSelf,0);}
                if(!PC.HUDUI||!PC.HUDUI->Workshop||PC.OwnerState.LifePhase!=ELDLifePhase::Dead){return false;}
                if(!PC.HUDUI->Workshop->IsOpen()&&Once(Now,2)){PC.HUDUI->ToggleWorkshop();}
                if(!PC.HUDUI->Workshop->IsOpen()||!Settled(Now,2.)){return false;}
                Check(PC.OwnerState.Pacing.SpawnCandidates.Num()==5&&Click(PC.HUDUI,TEXT("HUDSpawnChoice5")),TEXT("All five final spawn choices are available alongside the build"));
                return true;
            },20.});
        }
        if(Wanted.Contains(TEXT("Match_ResultsMoment")))
        {
            Pages.Add({TEXT("Match_ResultsMoment"),[this](ALDPlayerController& PC,double Now)
            {
                return WaitForResult(PC,Now)&&PC.ActiveWinnerMoment()!=nullptr;
            },900.});
        }
        Pages.Add({TEXT("Match_Results"),[this](ALDPlayerController& PC,double Now)
            {

                // The result is locked by the final field's ordinary end; only its clock is brought forward.
                if(!WaitForResult(PC,Now)){ResultsSeen=-1.;return false;}
                if(ResultsSeen<0.){ResultsSeen=Now;}
                return !PC.ActiveWinnerMoment()&&Now-ResultsSeen>=3.;
            },900.});
        Pages.Add({TEXT("Match_ResultsReplay"),[this](ALDPlayerController& PC,double Now)
            {
                const ALDGameState* GS=PC.GetWorld()->GetGameState<ALDGameState>();
                if(GS&&PC.HUDUI&&Once(Now,0))
                {
                    for(const FLDResultRow& Row:GS->MatchResult.Rows)
                    {
                        if(Row.ContenderId!=PC.OwnerState.ContenderId){PC.HUDUI->SelectResultContender(Row.ContenderId);break;}
                    }
                }
                return Settled(Now,1.);
            }});
        // The blueprint page with this match's record (saved when the result locked).
        Pages.Add({TEXT("Match_ResultsBlueprint"),[this](ALDPlayerController& PC,double Now)
            {
                if(PC.BuildBlueprints&&!PC.BuildBlueprints->IsViewerOpen()&&Once(Now,0,.5)){PC.BuildBlueprints->ToggleViewer();}
                return PC.BuildBlueprints&&PC.BuildBlueprints->IsViewerOpen()&&Settled(Now,1.6);
            }});
        // A focused presentation run does not depend on a particular sequence of random field sites or kills.
        if(Wanted.Contains(TEXT("Match_Scoreboard")))
        {
            const int32 Start=Pages.IndexOfByPredicate([](const FPage& P){return P.Name==TEXT("Match_Respawned");})+1;
            const int32 End=Pages.IndexOfByPredicate([](const FPage& P){return P.Name==TEXT("Match_Scoreboard");});
            if(Start>0&&End>Start&&!MakeArrayView(Pages).Slice(Start,End-Start).ContainsByPredicate([this](const FPage& P){return IsWanted(P.Name);})
                &&!DealerPages.ContainsByPredicate([this](const FPage& P){return IsWanted(P.Name);}))
            {Pages.RemoveAt(Start,End-Start);DealerPages.Reset();}
        }
    }
    double ResultsSeen=-1.;
    static int32 Guests(ALDPlayerController& PC)
    {
        const ALDGameState* GS=PC.GetWorld()->GetGameState<ALDGameState>();int32 Count=0;
        if(GS){for(const FLDLobbyMember& M:GS->DemoLobby.Members){Count+=M.Kind==ELDContenderKind::Human&&!M.Host;}}
        return Count;
    }
    static bool GuestReady(ALDPlayerController& PC)
    {
        const ALDGameState* GS=PC.GetWorld()->GetGameState<ALDGameState>();
        if(GS){for(const FLDLobbyMember& M:GS->DemoLobby.Members){if(M.Kind==ELDContenderKind::Human&&!M.Host){return M.Ready;}}}
        return false;
    }
    // The guest client: its own Lobby view before and after it readies, then its own match beside the host.
    void PlanClient()
    {
        Pages.Add({TEXT("Lobby_GuestNotReady"),[this](ALDPlayerController& PC,double Now)
            {return PC.RootUI&&InPhase(PC,ELDMatchPhase::Lobby)&&Guests(PC)==1&&Settled(Now,4.);},120.});
        Pages.Add({TEXT("Lobby_GuestReady"),[this](ALDPlayerController& PC,double Now)
            {if(Once(Now,0)){PC.SetDemoReady(true);}return PC.OwnerState.bReady&&Settled(Now,1.5);},30.});
        Pages.Add({TEXT("Lobby_GuestLast"),[this](ALDPlayerController& PC,double Now){return Settled(Now,6.);},30.,false});
        // The guest stays ready until the host starts, then plays: the network warning under the engine's own packet
        // simulation (this client only, switched off again), and the mini flag, which it enters while the host sprays so
        // the flag is contested, then leaves. It stays in the match until the results.
        Pages.Add({TEXT("Guest_Started"),[this](ALDPlayerController& PC,double Now)
            {
                for(int32 Try=0;Try<200;++Try){if(InPhase(PC,ELDMatchPhase::Lobby)&&!PC.OwnerState.bReady&&Once(Now,Try,2.*Try)){PC.SetDemoReady(true);}}
                // After the load bumper (an ink screen over the world, held 1.2 s after arrival, then faded): a long load can
                // use up the 8 s before the match shows, and the shot would catch the bumper instead of the world.
                return !InPhase(PC,ELDMatchPhase::Lobby)&&!InPhase(PC,ELDMatchPhase::Starting)&&Settled(Now,8.)
                    &&PC.RootUI&&!PC.RootUI->IsBumperShown();
            },600.,false});
        if(FParse::Param(FCommandLine::Get(),TEXT("LDUICoverageResearch")))
        {
            Pages.Add({TEXT("Guest_Research"),[this](ALDPlayerController& PC,double Now)
            {
                if(Once(Now,0))
                {
                    const TWeakPtr<FUICoverageProbe> Weak=AsShared();
                    PC.OnDevTestResult.AddLambda([Weak](const FLDDevTestResult& R)
                    {
                        const auto Self=Weak.Pin();if(!Self){return;}
                        if(R.RequestId==Self->ResearchReadRequest&&R.Status==ELDAdmissionStatus::Final&&R.bHasReceipt)
                        {
                            Self->bResearchSampleReceived=R.Receipt.Header.Outcome==ELDReceiptOutcome::Applied
                                &&R.Receipt.Research.Match==R.Generation&&!R.Receipt.Research.Facts.IsEmpty();
                        }
                        if(R.RequestId==Self->ResearchHostRequest&&R.Status==ELDAdmissionStatus::AdmissionRejected)
                        {Self->bResearchHostDenied=LDGrowthWire::Reason(R.Reason)==ELDGrowthReason::NotAuthority;}
                    });
                }
                if(Once(Now,1,.5)){ELDGrowthReason Reason;ResearchReadRequest=PC.SubmitDevTest(ELDDevTestOp::ReadResearch,0,Reason);}
                if(bResearchSampleReceived&&Once(Now,2))
                {ELDGrowthReason Reason;ResearchHostRequest=PC.SubmitDevTest(ELDDevTestOp::SetResearchSpeed,200,Reason);}
                if(!Settled(Now,5.)){return false;}
                Check(bResearchSampleReceived,TEXT("A real owning connection receives its authority research sample"));
                Check(bResearchHostDenied,TEXT("The server refuses a guest's match-wide research write"));
                return true;
            },15.,false});
            return;
        }
        Pages.Add({TEXT("Guest_NetSpike"),[this](ALDPlayerController& PC,double Now)
            {
                if(Once(Now,0)){PC.ConsoleCommand(TEXT("NetEmulation.PktLag 260"));}
                if(Once(Now,1,.2)){PC.ConsoleCommand(TEXT("NetEmulation.PktLoss 8"));}
                return Settled(Now,8.);
            },30.});
        Pages.Add({TEXT("Guest_NetCalm"),[this](ALDPlayerController& PC,double Now)
            {if(Once(Now,0)){PC.ConsoleCommand(TEXT("NetEmulation.Off"));}return Settled(Now,2.);},10.,false});
        {
            FPage& Flag=Pages.Add_GetRef({TEXT("Guest_FlagContested"),[this](ALDPlayerController& PC,double Now)
            {
                const FLDPublicMatchView* View=Match(PC);
                if(Once(Now,0)){HeldAt=-1.;Resize(PC,1920,1080);}
                // It steps in only once somebody is spraying (the host): alone it would simply win the flag.
                if(!View||FirstObjective(*View).Kind!=ELDObjectiveKind::MiniFlag||FirstObjective(*View).Phase!=ELDObjectivePhase::Open||FirstObjective(*View).SprayMs<=0){return false;}
                if(HeldAt<0.){HeldAt=Now;}
                static const FVector Within[]={FVector(50,-60,0),FVector(-40,-70,0),FVector(70,0,0)};
                for(int32 Try=0;Try<3;++Try)
                {
                    if(Now-HeldAt>=.1+Try*1.&&Once(Now,1+Try))
                    {
                        const APawn* Self=PC.GetPawn();
                        if(Self&&FVector::Dist2D(Self->GetActorLocation(),FirstObjective(*View).CentreCm)<120.){break;}
                        ELDGrowthReason Reason=ELDGrowthReason::None;
                        PC.SubmitDevTest(ELDDevTestOp::TeleportToCamera,0,Reason,NAME_None,0,0,FirstObjective(*View).CentreCm+Within[Try]+FVector(0,0,120));
                    }
                }
                return Now-HeldAt>=5.;
            },600.});
            Flag.Only=0;
        }
        Pages.Add({TEXT("Guest_FlagLeft"),[this](ALDPlayerController& PC,double Now)
            {
                const FLDPublicMatchView* View=Match(PC);
                if(Once(Now,0)){HeldAt=-1.;}
                const APawn* Self=PC.GetPawn();
                const bool bOut=View&&Self&&FVector::Dist2D(Self->GetActorLocation(),FirstObjective(*View).CentreCm)>double(FirstObjective(*View).RadiusCm)+100.;
                // The way out: eight bearings 7.6 m from the centre, the next one tried while the last found no surface to
                // stand on (a flag next to a building leaves some of them inside it).
                for(int32 Try=0;Try<8&&View&&View->Phase==ELDMatchPhase::Development&&!bOut;++Try)
                {
                    if(Once(Now,1+Try,Try*.6))
                    {
                        const double Angle=.4+UE_DOUBLE_TWO_PI*Try/8.;
                        ELDGrowthReason Reason=ELDGrowthReason::None;
                        PC.SubmitDevTest(ELDDevTestOp::TeleportToCamera,0,Reason,NAME_None,0,0,
                            FirstObjective(*View).CentreCm+FVector(FMath::Cos(Angle)*760.,FMath::Sin(Angle)*760.,120.));
                        break;
                    }
                }
                if(bOut&&HeldAt<0.){HeldAt=Now;}
                return bOut&&Now-HeldAt>=2.;
            },15.,false});
        Pages.Add({TEXT("Guest_Results"),[this](ALDPlayerController& PC,double Now){return InPhase(PC,ELDMatchPhase::Results)&&Settled(Now,4.);},1400.,false});
    }
    TWeakObjectPtr<ACameraActor> LineupCamera;
    ESlateVisibility RootShown=ESlateVisibility::SelfHitTestInvisible,HudShown=ESlateVisibility::SelfHitTestInvisible;
    double KillBase=-1.,KillSeenAt=-1.,StageBase=-1.,HeldAt=-1.;
    TWeakObjectPtr<ALDCharacter> PosedBody;
    FVector DealerSite=FVector::ZeroVector;
    bool bDealerClicked=false,bDealerInserted=false,bDealerClockHeld=false;
    double HurriedAt=-10.;
    TArray<FPage> DealerPages;
    int32 DealerEarliest=MAX_int32;
    // The dealer is out, in a field, with the host alive to go to it.
    static bool DealerOut(ALDPlayerController& PC)
    {
        const auto* Mode=PC.GetWorld()?PC.GetWorld()->GetAuthGameMode<ALDGameMode>():nullptr;
        return Mode&&Mode->GetPeddler().bSpawned&&!Mode->GetPeddler().bGone&&InPhase(PC,ELDMatchPhase::Development)&&PC.OwnerState.LifePhase==ELDLifePhase::Alive;
    }
    TArray<TWeakObjectPtr<AActor>> HiddenBodies;
    double DeadAt=0.;
    bool bSecondLife=false;

    bool Tick(float)
    {
        const double Now=FPlatformTime::Seconds();
        // The fault plan's last page left the room: the host travels to the frontend, so the run ends here.
        if(bFaultLeft)
        {
            Check(Missed.IsEmpty(),TEXT("Every planned page was reached"),FString::Join(Missed,TEXT(", ")));
            return Finish();
        }
        if(Now-Began>1750.){Check(false,TEXT("The UI coverage capture finished in time"),FString::Printf(TEXT("page %d"),Page));return Finish();}
        ALDPlayerController* PC=Owner.Get();
        if(!PC||!PC->GetLocalPlayer()){return true;}
        if(Page>=Pages.Num())
        {
            Check(Missed.IsEmpty(),TEXT("Every planned page was reached"),FString::Join(Missed,TEXT(", ")));
            return Finish();
        }
        if(Step==0&&!bClient&&!Wanted.IsEmpty())
        {
            bool bLeft=false;
            for(int32 Index=Page;Index<Pages.Num()&&!bLeft;++Index){bLeft=IsWanted(Pages[Index].Name);}
            for(int32 Index=0;!bDealerInserted&&Index<DealerPages.Num()&&!bLeft;++Index){bLeft=IsWanted(DealerPages[Index].Name);}
            if(!bLeft)
            {
                Check(Missed.IsEmpty(),TEXT("Every planned page was reached"),FString::Join(Missed,TEXT(", ")));
                return Finish();
            }
        }
        // A page only waiting for its site (it hurries the clock) gives way to an arena that is up now and is redone after it.
        if(Step==1&&Now-HurriedAt<1.)
        {
            const int32 Arena=ArenaAhead(*PC);
            if(Arena!=INDEX_NONE)
            {
                FPage Moved=MoveTemp(Pages[Arena]);
                Pages.RemoveAt(Arena);
                Pages.Insert(MoveTemp(Moved),Page);
                Step=0;Combo=0;HurriedAt=-10.;
            }
        }
        if(Step==0&&!bDealerInserted&&!DealerPages.IsEmpty()&&Page>=DealerEarliest&&DealerOut(*PC))
        {
            const FLDPublicMatchView* View=Match(*PC);
            bDealerClockHeld=View&&View->Timeline.bCountdownPaused;
            Pages.Insert(DealerPages,Page);
            bDealerInserted=true;
        }
        FPage& Current=Pages[Page];
        if(Step==0){PageAt=Now;Step=1;Fired.Reset();}
        if(Step==1)
        {
            if(Now-PageAt>Current.Timeout)
            {
                Missed.Add(Current.Name);Step=0;Combo=0;++Page;
                // A run that has lost its way only waits out one timeout after another: stop and say where.
                if(Missed.Num()>=3)
                {
                    Check(false,TEXT("The run stopped after three missed pages"),FString::Join(Missed,TEXT(", ")));
                    return Finish();
                }
                return true;
            }
            if(!Current.Enter(*PC,Now)){return true;}
            if(!IsWanted(Current.Name)){Step=0;Combo=0;++Page;return true;}
            Step=2;Combo=0;
        }
        // Every page at 1920x1080 and 100 % text; -LDUICoverageAllSizes adds 1280x720 and 125 % text;
        // -LDUICoverageWide adds a 21:9 window and the interface at 110 % instead.
        const bool bMoment=Current.Name==TEXT("Match_ResultsMoment");
        const bool bSizes=Current.bAllSizes&&Current.Only<0;
        const int32 Count=bSizes&&bWide?(bMoment?2:3):bSizes&&bAllSizes?(bMoment?2:4):1;
        if(Combo>=Count){Step=0;Combo=0;++Page;return true;}
        const FCombo& Next=Combos[Current.Only>=0?Current.Only:bWide&&Combo>0?Combo+3:Combo];
        if(Step==2)
        {
            if(Current.Only<0)
            {
                Resize(*PC,Next.W,Next.H);
                if(PC->Controls){PC->Controls->TextScale=Next.Text;}
                if(bWide){if(auto* Interface=GetMutableDefault<UUserInterfaceSettings>()){Interface->ApplicationScale=Next.Interface;}}
            }
            Due=FMath::Max(Due,Now+.6);Step=3;return true;
        }
        if(Now<Due){return true;}
        if(bMoment&&!bCapturing){Check(PC->ActiveWinnerMoment()!=nullptr,TEXT("The winner moment is still on screen"),Next.Tag);}
        if(!bCapturing&&Current.Name.StartsWith(TEXT("Match_Research"))&&PC->HUDUI&&PC->HUDUI->DevTestPanel)
        {CheckResearchLayout(*PC->HUDUI->DevTestPanel,Current.Name+TEXT("_")+Next.Tag);}
        if(Capture(FString::Printf(TEXT("%s_%s.png"),*Current.Name,Next.Tag))){return true;}
        ++Combo;Step=2;
        return true;
    }
};

void StartUICoverageProbe(ALDPlayerController& PC)
{
    const bool bClient=FParse::Param(FCommandLine::Get(),TEXT("LDUICoverageClient"));
    if(!FParse::Param(FCommandLine::Get(),TEXT("LDUICoverageProbe"))||!PC.GetLocalPlayer()){return;}
    // The guest probe runs in the room it joined (not on the frontend it starts from); every other probe is the host's.
    if(bClient?PC.IsFrontend()||PC.HasAuthority():!PC.HasAuthority()){return;}
    static bool bClientStarted=false;
    if(bClient){if(bClientStarted){return;}bClientStarted=true;}
    auto Probe=MakeShared<FUICoverageProbe>();Probe->Owner=&PC;
    FParse::Value(FCommandLine::Get(),TEXT("LDUICoverageOutput="),Probe->Output);
    if(Probe->Output.IsEmpty()){Probe->Output=FPaths::ProjectSavedDir()/TEXT("UICoverage");}
    Probe->bFrontend=FParse::Param(FCommandLine::Get(),TEXT("LDUICoverageFrontend"));
    // A Slate tooltip opens its own window, which a -RenderOffScreen process cannot create; hover shots use painted hover
    // states only.
    FSlateApplication::Get().SetAllowTooltips(false);
    Probe->bClient=bClient;
    Probe->bWide=FParse::Param(FCommandLine::Get(),TEXT("LDUICoverageWide"));
    Probe->bAllSizes=FParse::Param(FCommandLine::Get(),TEXT("LDUICoverageAllSizes"));
    FString Names;
    if(FParse::Value(FCommandLine::Get(),TEXT("LDUICoveragePages="),Names,false)){Names.ParseIntoArray(Probe->Wanted,TEXT(","));}
    if(Probe->bFrontend){Probe->PlanFrontend();}else if(bClient){Probe->PlanClient();}
    else{Probe->PlanMatch();if(Probe->WantsOnlyResults()){Probe->PlanDirectResults();}else if(Probe->WantsOnlyTether()){Probe->PlanTether();}else if(Probe->WantsOnlyFault()){Probe->PlanFault();}}
    FTSTicker::GetCoreTicker().AddTicker(FTickerDelegate::CreateLambda([Probe](float Delta){return Probe->Tick(Delta);}));
}
}
#endif
