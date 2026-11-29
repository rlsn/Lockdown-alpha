"""Validate the selected native rule tests, or plan a run.

A full run must report exactly REQUIRED_TESTS. A run narrowed by path prefixes (--prefix) is a development aid and
never a gate. A run that only leaves out IMPORT_TESTS (--skip-import) is a gate only where CIChangeScope.py found no
change to their inputs. Runs without IMPORT_TESTS use the small runtime fixture profile instead of generating every
import mutation case.
"""

import argparse
import json
import re
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]
SUITE = "Lockdown.Rules"


REQUIRED_TESTS = frozenset(
    {
        "Lockdown.Rules.Vision.FogDistanceField",
        "Lockdown.Rules.DemoVision.GeometryParity",
        "Lockdown.Rules.DemoVision.RelativeHeightRange",
        "Lockdown.Rules.DemoVision.CoveragePublication",
        "Lockdown.Rules.DemoVision.ArrivalRoutes",
        "Lockdown.Rules.DemoVision.PatrolCorridor",
        "Lockdown.Rules.ArtCatalog",
        "Lockdown.Rules.Art.BasketballRuntime",
        "Lockdown.Rules.DemoGround.ParityAndCache",
        "Lockdown.Rules.DemoGround.SkillLanding",
        "Lockdown.Rules.DemoGround.PushLanding",
        "Lockdown.Rules.DemoGround.BossBodyAdmission",
        "Lockdown.Rules.DemoMotionProbe.RampSeamSupport",
        "Lockdown.Rules.DemoMotionProbe.TerrainTraversal",
        "Lockdown.Rules.DemoMotionProbe.LedgeNavigation",
        "Lockdown.Rules.DemoMotionProbe.PlanStartLayer",
        "Lockdown.Rules.DemoMotionProbe.Stationary",
        "Lockdown.Rules.DemoMotionProbe.StationarySupport",
        "Lockdown.Rules.ArtCatalogAsset",
        "Lockdown.Rules.ArtDecorations",
        "Lockdown.Rules.StaticScene.PersistenceAndBinding",
        "Lockdown.Rules.StaticScene.CopyIdentityAndSafety",
        "Lockdown.Rules.StaticScene.ReplacementFloorAndOverlay",
        "Lockdown.Rules.StaticScene.SharedTrainingCopies",
        "Lockdown.Rules.StaticScene.OptionalAnchorMinimums",
        "Lockdown.Rules.StaticScene.AuthoredCampInstances",
        "Lockdown.Rules.StaticScene.CampPhysicalPlacement",
        "Lockdown.Rules.StaticScene.NativeSightEdits",
        "Lockdown.Rules.StaticScene.MapTraversal",
        "Lockdown.Rules.StaticScene.TraversalTopology",
        "Lockdown.Rules.StaticScene.RelativeHeightVision",
        "Lockdown.Rules.StaticScene.RelativeHeightMap",
        "Lockdown.Rules.SceneTags.CollisionAndNavigation",
        "Lockdown.Rules.SceneTags.SightAndTerrain",
        "Lockdown.Rules.SceneTags.NativeMeshSight",
        "Lockdown.Rules.AudioCatalog",
        "Lockdown.Rules.AudioCatalogAsset",
        "Lockdown.Rules.AudioCueOwn",
        "Lockdown.Rules.AudioMusicSelection",
        "Lockdown.Rules.AudioFeelSync",
        "Lockdown.Rules.ActionMotionFamilies",
        "Lockdown.Rules.AudioCuePublic",
        "Lockdown.Rules.BuildEvaluation.Horizon",
        "Lockdown.Rules.BuildEvaluation.Input",
        "Lockdown.Rules.BuildEvaluation.OperationGates",
        "Lockdown.Rules.BuildEvaluation.Policy",
        "Lockdown.Rules.BuildEvaluation.Seeds",
        "Lockdown.Rules.BuildEvaluation.WorkshopPlan",
        "Lockdown.Rules.BuildBlueprint.Serialize",
        "Lockdown.Rules.BuildBlueprint.Validate",
        "Lockdown.Rules.BuildBlueprint.Prune",
        "Lockdown.Rules.BuildBlueprint.Attribution",
        "Lockdown.Rules.CampDecision",
        "Lockdown.Rules.CombatReceiptBurst",
        "Lockdown.Rules.ControlMappings",
        "Lockdown.Rules.DemoContent.ApprovedSnapshotReuse",
        "Lockdown.Rules.DemoContent.AtomicAssetRoundTrip",
        "Lockdown.Rules.DemoContent.CaseFoldedLookup",
        "Lockdown.Rules.DemoContent.DevReload",
        "Lockdown.Rules.DemoContent.DisplayStringTable",
        "Lockdown.Rules.DemoContent.GrowthCatalog",
        "Lockdown.Rules.DemoContent.StrictRefusal",
        "Lockdown.Rules.DemoContent.TypedProjection",
        "Lockdown.Rules.DemoCamp.Roster",
        "Lockdown.Rules.DemoCamp.Lifecycle",
        "Lockdown.Rules.DemoCamp.Retaliation",
        "Lockdown.Rules.DemoCamp.ReturnReset",
        "Lockdown.Rules.DemoCamp.ReturnDeadEnd",
        "Lockdown.Rules.DemoCamp.Growth",
        "Lockdown.Rules.DemoCamp.Species",
        "Lockdown.Rules.FieldEcology.AnnouncedPlacement",
        "Lockdown.Rules.FieldEcology.JointDeployment",
        "Lockdown.Rules.FieldEcology.RecoveryEligibility",
        "Lockdown.Rules.DemoCamp.SkillGeometry",
        "Lockdown.Rules.DemoCamp.SkillDelivery",
        "Lockdown.Rules.DemoAirdrop.Rules",
        "Lockdown.Rules.DemoAirdrop.Rewards",
        "Lockdown.Rules.DemoAirdropApprovedSchedule",
        "Lockdown.Rules.DemoFieldMarkers",
        "Lockdown.Rules.DemoLeader.Rules",
        "Lockdown.Rules.DemoBoss.Rules",
        "Lockdown.Rules.DemoBossFieldLifecycle",
        "Lockdown.Rules.DemoCamp.ObservedFacts",
        "Lockdown.Rules.DemoCapture.SprayAndGuard",
        "Lockdown.Rules.DemoCapture.GuardFreeze",
        "Lockdown.Rules.DemoCapture.GuardNeedsOwner",
        "Lockdown.Rules.DemoCapture.SprayInterrupt",
        "Lockdown.Rules.DemoCapture.GraffitiCleared",
        "Lockdown.Rules.DemoCapture.ShowdownContribution",
        "Lockdown.Rules.DemoCapture.ShowdownRespawnCutoff",
        "Lockdown.Rules.DemoCapture.CombatHitInterrupt",
        "Lockdown.Rules.DemoCapture.ProtectionAndContracts",
        "Lockdown.Rules.DemoCapture.Geometry",
        "Lockdown.Rules.DemoCapture.PublicViews",
        "Lockdown.Rules.DemoCapture.ProviderGate",
        "Lockdown.Rules.DemoCapture.SessionEndgame",
        "Lockdown.Rules.DemoCapture.ShowdownAntiStalemate",
        "Lockdown.Rules.DemoCapture.ShowdownGuardFloor",
        "Lockdown.Rules.DemoCapture.ContestPause",
        "Lockdown.Rules.DemoCapture.PausedContestSteps",
        "Lockdown.Rules.DemoCombatPrimitives.HardControlDiminish",
        "Lockdown.Rules.DemoCombatPrimitives.ReduceReadyAt",
        "Lockdown.Rules.DemoCombatPrimitives.SlowCleanse",
        "Lockdown.Rules.DemoCombatPrimitives.CommitControl",
        "Lockdown.Rules.DemoSkillExpansion.DashCapsuleContact",
        "Lockdown.Rules.DemoSkillExpansion.MitigationAndAttackSlow",
        "Lockdown.Rules.DemoSkillExpansion.PublicEffects",
        "Lockdown.Rules.DemoSkillExpansion.GroundWarningFromWindup",
        "Lockdown.Rules.DemoSkillExpansion.IncomingLock",
        "Lockdown.Rules.DemoSkillExpansion.FlightLooks",
        "Lockdown.Rules.DemoSkillExpansion.CatalogGrowthBounds",
        "Lockdown.Rules.DemoBuildPrimitives.KeywordRules",
        "Lockdown.Rules.DemoBuildPrimitives.Silence",
        "Lockdown.Rules.DemoBuildPrimitives.SharedBreachAndBurn",
        "Lockdown.Rules.DemoBuildPrimitives.RootOnSlowed",
        "Lockdown.Rules.DemoBuildPrimitives.BuildSafeWindow",
        "Lockdown.Rules.DemoBuildPrimitives.BasicWindupCancelRefund",
        "Lockdown.Rules.DemoBuildPrimitives.ZonePulses",
        "Lockdown.Rules.DemoBuildPrimitives.EmpowerCharges",
        "Lockdown.Rules.DemoBuildPrimitives.FullDebuffObservation",
        "Lockdown.Rules.DemoElements.Rules",
        "Lockdown.Rules.DemoElements.FogAndSlot",
        "Lockdown.Rules.DemoElements.DualNative",
        "Lockdown.Rules.DemoElements.Brace",
        # Issue #287 P4: elements, reactions, ground states and the 1v1 bounce.
        "Lockdown.Rules.Combat.Elements.Matrix",
        "Lockdown.Rules.Combat.Elements.MedalTier3Secondary",
        "Lockdown.Rules.Combat.Elements.Shock",
        "Lockdown.Rules.Combat.Elements.Rot",
        "Lockdown.Rules.Combat.GroundState.Transitions",
        "Lockdown.Rules.Combat.GroundState.Caps",
        "Lockdown.Rules.Combat.OneVsOne.Bounce",
        "Lockdown.Rules.Combat.Skills.N4Bag",
        "Lockdown.Rules.Combat.Momentum.Income",
        "Lockdown.Rules.Combat.Momentum.Spend",
        "Lockdown.Rules.Combat.Momentum.Idle",
        "Lockdown.Rules.Combat.Combo.Steps",
        "Lockdown.Rules.Growth.SkillRank.Retired",
        "Lockdown.Rules.Growth.SkillRank.CardHosts",
        "Lockdown.Rules.Growth.SkillRank.Refund",
        "Lockdown.Rules.Combat.SkillRank.Patches",
        "Lockdown.Rules.Combat.SkillRank.Riders",
        "Lockdown.Rules.Combat.SkillRank.TrapWire",
        "Lockdown.Rules.Combat.Events.AttributeMarginal",
        "Lockdown.Rules.Combat.Events.DefenseBudget",
        "Lockdown.Rules.Combat.Events.HitBudget",
        "Lockdown.Rules.Combat.Events.ProjectileCounterplay",
        "Lockdown.Rules.Combat.Events.TrapFuse",
        "Lockdown.Rules.Combat.Events.ZoneHaste",
        "Lockdown.Rules.DemoCore.BodyIdentity",
        "Lockdown.Rules.DemoCore.CaptureCompletesInsideStep",
        "Lockdown.Rules.DemoCore.CheckedTime",
        "Lockdown.Rules.DemoCore.ClockProjection",
        "Lockdown.Rules.DemoCore.RewardSettlementBeforeClose",
        "Lockdown.Rules.DemoCore.ScopedAuthority",
        "Lockdown.Rules.DemoCore.ReconnectProtection",
        "Lockdown.Rules.DemoCoreProbe.ArrivalTurn",
        "Lockdown.Rules.DemoCoreProbe.GrowthTiming",
        "Lockdown.Rules.DemoCoreProbe.TrainingTarget",
        "Lockdown.Rules.DemoMotionProbe.Slide",
        "Lockdown.Rules.DemoMotionProbe.StepUpRollback",
        "Lockdown.Rules.DemoMotionProbe.LedgeRevert",
        "Lockdown.Rules.DemoMotionProbe.LedgeRetryEndsWalking",
        "Lockdown.Rules.DemoMotionProbe.LedgeRetryThenFloorAdjust",
        "Lockdown.Rules.DemoMotionProbe.FallingImpactAirControl",
        "Lockdown.Rules.DemoMotionProbe.FallingApexNoRefund",
        "Lockdown.Rules.DemoMotionProbe.PinnedDepenetration",
        "Lockdown.Rules.DemoMotionProbe.SupportTransitions",
        "Lockdown.Rules.DemoMotionProbe.UnrecordedMoveRejected",
        "Lockdown.Rules.DemoMotionProbe.DashStopsAtWall",
        "Lockdown.Rules.DemoMotionProbe.DashIntoDemoMap",
        "Lockdown.Rules.DemoSpawn.UnbiasedSample",
        "Lockdown.Rules.DemoAttributeProjection.ApprovedLevels",
        "Lockdown.Rules.DemoAttributeProjection.StatPoints",
        "Lockdown.Rules.DemoAttributeProjection.Envelope",
        "Lockdown.Rules.DemoAttributeProjection.Refusals",
        "Lockdown.Rules.DemoAttributeProjection.ResourceMaxChange",
        "Lockdown.Rules.DemoAttributeProjection.TemporaryTerms",
        "Lockdown.Rules.DemoBuildExpansion.Slow",
        "Lockdown.Rules.DemoBuildExpansion.TimedBonus",
        "Lockdown.Rules.DemoBuildExpansion.ConditionalTriggers",
        "Lockdown.Rules.DemoCombatEvaluation.ControlAmplify",
        "Lockdown.Rules.DemoBodyMotion.Timelines",
        "Lockdown.Rules.DemoBodyMotion.HitLayers",
        "Lockdown.Rules.DemoBodyMotion.SliceLayers",
        "Lockdown.Rules.DemoPathSteering.HeldGoal",
        "Lockdown.Rules.DemoPathSteering.RestCrowd",
        "Lockdown.Rules.DemoCombatCues.CancelledRecovery",
        "Lockdown.Rules.DemoCombatCues.Selection",
        "Lockdown.Rules.DemoControlFeel.HeldMove",
        "Lockdown.Rules.DemoControlFeel.PreInput",
        "Lockdown.Rules.DemoControlFeel.ModelPicking",
        "Lockdown.Rules.DemoControlFeel.PresentedModelPicking",
        "Lockdown.Rules.LocalSettingsCameraZoom",
        "Lockdown.Rules.LocalSettingsZoomMigration",
        "Lockdown.Rules.DemoControlFeel.SourceBuffer",
        "Lockdown.Rules.DemoControlFeel.ShiftQueue",
        "Lockdown.Rules.DemoControlFeel.AttackClick",
        "Lockdown.Rules.DemoControlFeel.RefusedSkillKeepsOrder",
        "Lockdown.Rules.DemoControlFeel.AutoAttackAfterCast",
        "Lockdown.Rules.DemoControlFeel.ElevationAimAndClip",
        "Lockdown.Rules.DemoControl.TauntForcedTarget",
        "Lockdown.Rules.DemoMechanics.ShieldEvents",
        "Lockdown.Rules.DemoMechanics.Knockback",
        "Lockdown.Rules.DemoMechanics.Periodic",
        "Lockdown.Rules.SkillCraft.Merge",
        "Lockdown.Rules.SkillCraft.Catalog",
        "Lockdown.Rules.SkillCraft.LibraryMerge",
        "Lockdown.Rules.SkillCraft.LibraryFits",
        "Lockdown.Rules.SkillCraft.LibraryCatalog",
        "Lockdown.Rules.SkillCraft.Castable",
        "Lockdown.Rules.SkillCraft.OfferCastable",
        "Lockdown.Rules.SkillCraft.Recipe",
        "Lockdown.Rules.SkillCraft.Passives",
        "Lockdown.Rules.SkillCraft.Shortfall",
        "Lockdown.Rules.SkillCraft.RefundBound",
        "Lockdown.Rules.SkillCraft.InvariantFit",
        "Lockdown.Rules.SkillCraft.InvariantOrder",
        "Lockdown.Rules.SkillCraft.InvariantCopies",
        "Lockdown.Rules.SkillCraft.InvariantCostFloor",
        "Lockdown.Rules.SkillCraft.InvariantDomains",
        "Lockdown.Rules.SkillCraft.Compatibility",
        "Lockdown.Rules.DemoControl.TauntRestore",
        "Lockdown.Rules.DemoCombatEvaluation.Damage",
        "Lockdown.Rules.DemoCombatEvaluation.DamageDomains",
        "Lockdown.Rules.DemoCombatEvaluation.ExactDamage",
        "Lockdown.Rules.DemoCombatEvaluation.BasicTiming",
        "Lockdown.Rules.DemoCombatEvaluation.TimingDomains",
        "Lockdown.Rules.DemoCombatStatus.Cooldown",
        "Lockdown.Rules.DemoCombatStatus.OutOfCombatRecovery",
        "Lockdown.Rules.DemoCombatStatus.DormRecovery",
        "Lockdown.Rules.DemoCombatStatus.Regen",
        "Lockdown.Rules.DemoCombatStatus.Roots",
        "Lockdown.Rules.DemoCombatStatus.Shield",
        "Lockdown.Rules.DemoCombatSources.CooldownTracks",
        "Lockdown.Rules.DemoCombatSources.CraftedSlotTracks",
        "Lockdown.Rules.DemoCombatSources.WindupBuildGuard",
        "Lockdown.Rules.DemoCombatSources.InnateDash",
        "Lockdown.Rules.DemoCombatSources.SkillCharges",
        "Lockdown.Rules.DemoCombatSources.CommittedBasicRelease",
        "Lockdown.Rules.DemoCombatSources.DirectSequenceWindow",
        "Lockdown.Rules.DemoControl.ActionMatrix",
        "Lockdown.Rules.DemoControl.EmpowerOnce",
        "Lockdown.Rules.DemoControl.ExpansionContent",
        "Lockdown.Rules.DemoEntryContract",
        "Lockdown.Rules.DemoEntryObservation",
        "Lockdown.Rules.DemoGrowthWire",
        "Lockdown.Rules.DemoGrowthRequests",
        "Lockdown.Rules.DemoGrowthProgression",
        "Lockdown.Rules.DemoGrowthOpening",
        "Lockdown.Rules.DemoGrowthOpeningPool",
        "Lockdown.Rules.DemoGrowthPrivacySchema",
        "Lockdown.Rules.DemoGrowthBuildRules",
        "Lockdown.Rules.DemoGrowthBuildCommands",
        "Lockdown.Rules.DemoAssist.Contributions",
        "Lockdown.Rules.DemoAssist.RewardSplit",
        "Lockdown.Rules.DemoAssist.KillFeedAndResult",
        "Lockdown.Rules.DemoAssist.Settlement",
        "Lockdown.Rules.DamageRecap.Window",
        "Lockdown.Rules.DamageRecap.Display",
        "Lockdown.Rules.DamageRecap.Chain",
        "Lockdown.Rules.DamageRecap.ChainDisplay",
        "Lockdown.Rules.DamageRecap.ChainSources",
        "Lockdown.Rules.DamageRecap.AssistOrdering",
        "Lockdown.Rules.DamageRecap.LiveSight",
        "Lockdown.Rules.DemoGrowthSkillGrowth",
        "Lockdown.Rules.DemoRest.Services.Gates",
        "Lockdown.Rules.DemoRest.Services.Respec",
        "Lockdown.Rules.DemoRest.Services.ReplaceForget",
        "Lockdown.Rules.DemoRest.Services.ForgetReclaim",
        "Lockdown.Rules.DemoFinalMod.ChoiceAndLock",
        "Lockdown.Rules.DemoFinalMod.HitAndRun",
        "Lockdown.Rules.DemoFinalMod.ClearOut",
        "Lockdown.Rules.DemoFinalMod.KillSeconds",
        "Lockdown.Rules.DemoCapture.GuardCheckpoint",
        "Lockdown.Rules.DemoFinalMod.Usurp",
        "Lockdown.Rules.DemoFinalMod.PrivatePole",
        "Lockdown.Rules.DemoFinalMod.SameInstantSettlement",
        "Lockdown.Rules.DemoFinalMod.ZoneGeometry",
        "Lockdown.Rules.DemoFieldReward.Draw",
        "Lockdown.Rules.DemoRest.Timeline",
        "Lockdown.Rules.DemoRest.ReadyEarly",
        "Lockdown.Rules.DemoRest.PhasePolicy",
        "Lockdown.Rules.DemoRest.EntryHold",
        "Lockdown.Rules.DemoRest.SpawnIdentity",
        "Lockdown.Rules.DemoRest.Objective.Flag",
        "Lockdown.Rules.DemoRest.Objective.Arena",
        "Lockdown.Rules.DemoRest.Objective.KeptAcrossSteps",
        "Lockdown.Rules.DemoRest.Respawn.Choice",
        "Lockdown.Rules.DemoRest.Bounty",
        "Lockdown.Rules.DemoRest.DailyModifiers",
        "Lockdown.Rules.DemoRest.CampAffixes",
        "Lockdown.Rules.DemoRest.Explore.Locker",
        "Lockdown.Rules.DemoRest.Explore.Peddler",
        "Lockdown.Rules.DemoPK.FormatDraw",
        "Lockdown.Rules.DemoPK.Ring",
        "Lockdown.Rules.DemoPK.Outcome",
        "Lockdown.Rules.DemoPK.Awards",
        "Lockdown.Rules.DemoShowdown.Ring",
        "Lockdown.Rules.DemoShowdown.RingOutsideTime",
        "Lockdown.Rules.DemoDevTestCommands",
        "Lockdown.Rules.DemoDevSceneTools",
        "Lockdown.Rules.DemoInputByteIntegrity",
        "Lockdown.Rules.DemoLobbyAuthority",
        "Lockdown.Rules.DemoLobbyReadModel",
        "Lockdown.Rules.DemoMatchIdentity",
        "Lockdown.Rules.DemoOpponentPolicy.CampCost",
        "Lockdown.Rules.DemoOpponentPolicy.ChoiceOrder",
        "Lockdown.Rules.DemoOpponentPolicy.CaptureUrgency",
        "Lockdown.Rules.DemoOpponentPolicy.RetryBounds",
        "Lockdown.Rules.DemoOpponentPolicy.Priorities",
        "Lockdown.Rules.DemoOpponentPolicy.Projections",
        "Lockdown.Rules.DemoOpponentPolicy.Outcomes",
        "Lockdown.Rules.DemoOpponentPolicy.Requests",
        "Lockdown.Rules.DemoOpponentPolicy.InnateDash",
        "Lockdown.Rules.DemoOpponentPolicy.RecoveryEscapeKept",
        "Lockdown.Rules.DemoOpponentPolicy.DormRecovery",
        "Lockdown.Rules.DemoOpponentPolicy.Airdrop",
        "Lockdown.Rules.DemoOpponentPolicy.BreakoutGoal",
        "Lockdown.Rules.DemoOpponentPolicy.CraftedTerms",
        "Lockdown.Rules.DemoOpponentPolicy.CraftedCards",
        "Lockdown.Rules.DemoOpponentPolicy.CraftedAfford",
        "Lockdown.Rules.DemoOpponentPolicy.CraftedDeliveries",
        "Lockdown.Rules.DemoOpponentPolicy.CraftedCasts",
        "Lockdown.Rules.DemoOpponentPolicy.PassiveScore",
        "Lockdown.Rules.DemoOpponentPolicy.HuntLeader",
        "Lockdown.Rules.DemoOpponentPolicy.AvoidBoss",
        "Lockdown.Rules.DemoOpponentPolicy.BossEscapeKept",
        "Lockdown.Rules.DemoOpponentPolicy.WalkRefusals",
        "Lockdown.Rules.DemoOpponentPolicy.Objective",
        "Lockdown.Rules.DemoOpponentPolicy.Explore",
        "Lockdown.Rules.DemoOpponentPolicy.ShopBuy",
        "Lockdown.Rules.DemoOpponentPolicy.RestRebuilds",
        "Lockdown.Rules.DemoOpponentPolicy.Training",
        "Lockdown.Rules.DemoOpponentPolicy.PKFight",
        "Lockdown.Rules.DemoOpponentPolicy.GroundPathCost",
        "Lockdown.Rules.DemoOpponentPolicy.BodyDetours",
        "Lockdown.Rules.DemoOpponentPolicy.CastWarnings",
        "Lockdown.Rules.DemoOpponentPolicy.DodgeWay",
        "Lockdown.Rules.DemoOpponentPolicy.EmpowerHost",
        "Lockdown.Rules.DemoOpponentPolicy.StreetRing",
        "Lockdown.Rules.DemoOpponentPolicy.RecoveryOrb",
        "Lockdown.Rules.BuildEvaluation.WarningsAndLead",
        "Lockdown.Rules.DemoOpponentProbe.ReturnHold",
        "Lockdown.Rules.DemoOrders.AttackMoveCandidate",
        "Lockdown.Rules.DemoOrders.BookIsolation",
        "Lockdown.Rules.DemoOrders.ChasePress",
        "Lockdown.Rules.DemoOwnerViewTeardown",
        "Lockdown.Rules.DemoSessionReceipts",
        "Lockdown.Rules.DemoVision.Codec",
        "Lockdown.Rules.DemoVision.Privacy",
        "Lockdown.Rules.DemoVision.Ordering",
        "Lockdown.Rules.DemoVision.Handles",
        "Lockdown.Rules.DemoVision.Termination",
        "Lockdown.Rules.DemoVision.Sight",
        "Lockdown.Rules.DemoVision.TreeSight",
        "Lockdown.Rules.DemoVision.TieredSight",
        "Lockdown.Rules.DemoVision.ActionCues",
        "Lockdown.Rules.DemoVision.Projectiles",
        "Lockdown.Rules.DemoVision.EffectAccess",
        "Lockdown.Rules.DemoVision.Presentation",
        "Lockdown.Rules.DemoVision.AdaptiveTiming",
        "Lockdown.Rules.DemoVision.DelayedHistory",
        "Lockdown.Rules.DemoVision.PropFade",
        "Lockdown.Rules.DemoVision.FlightTrail",
        "Lockdown.Rules.DemoVision.OpponentActives",
        "Lockdown.Rules.DemoVision.FullStatusBound",
        "Lockdown.Rules.DemoWorld.TypedProjection",
        "Lockdown.Rules.DemoWorld.ExactSignedGeometry",
        "Lockdown.Rules.DemoWorld.SavedCollisionResponses",
        "Lockdown.Rules.DemoWorld.SavedConvexTransform",
        "Lockdown.Rules.DemoWorld.AtomicAssetRoundTrip",
        "Lockdown.Rules.HUDLifeStatus",
        "Lockdown.Rules.HUDCraftDescription",
        "Lockdown.Rules.HUDDeliveryPicker",
        "Lockdown.Rules.HUDCraftPayloadLines",
        "Lockdown.Rules.HUDCastLook",
        "Lockdown.Rules.HUDChoicesFieldReplace",
        "Lockdown.Rules.HUDReadModelGate",
        "Lockdown.Rules.HUDActionView",
        "Lockdown.Rules.HUDCombatOwnerView",
        "Lockdown.Rules.HUDSelfIcons",
        "Lockdown.Rules.HUDSelfIconsNotice",
        "Lockdown.Rules.HUDIcons",
        "Lockdown.Rules.HUDContentParameters",
        "Lockdown.Rules.HUDCardText",
        "Lockdown.Rules.HUDCardFaces",
        "Lockdown.Rules.HUDStatWheel",
        "Lockdown.Rules.HUDPaintOpacity",
        "Lockdown.Rules.HUDBuildGate",
        "Lockdown.Rules.HUDAttributeView",
        "Lockdown.Rules.BuildRingGeometry",
        "Lockdown.Rules.BuildRingLayout",
        "Lockdown.Rules.BuildRingIntent",
        "Lockdown.Rules.HUDCardSelfCheck",
        "Lockdown.Rules.HUDOwnResources",
        "Lockdown.Rules.HUDRegenDisplay",
        "Lockdown.Rules.DemoCombat.RegenRates",
        "Lockdown.Rules.HUDPublicMatch",
        "Lockdown.Rules.HUDCircleColumns",
        "Lockdown.Rules.HUDMatchTimer",
        "Lockdown.Rules.HUDObservationBoundary",
        "Lockdown.Rules.HUDBasicAttackTerm",
        "Lockdown.Rules.HUDIdentityPalette",
        "Lockdown.Rules.HUDCooldownText",
        "Lockdown.Rules.HUDActionStates",
        "Lockdown.Rules.HUDDeathCause",
        "Lockdown.Rules.HUDKillFeedSelf",
        "Lockdown.Rules.HUDEventFeed",
        "Lockdown.Rules.HUDScoreBug",
        "Lockdown.Rules.HUDScoreboard",
        "Lockdown.Rules.LocalSettingsScoreboardMigration",
        "Lockdown.Rules.LocalSettingsDiagnostics",
        "Lockdown.Rules.LocalSettingsMarkMigration",
        "Lockdown.Rules.LocalSettingsItemKeysMigration",
        "Lockdown.Rules.LocalSettingsSkillEMigration",
        "Lockdown.Rules.PlaytestLog.Format",
        "Lockdown.Rules.PlaytestLog.RateLimit",
        "Lockdown.Rules.PlaytestLog.PeriodicGate",
        "Lockdown.Rules.PlaytestLog.PerfWindow",
        "Lockdown.Rules.PlaytestLog.MarkMatch",
        "Lockdown.Rules.PlaytestLog.HitVamp",
        "Lockdown.Rules.LocalSettingsPreferenceGroups",
        "Lockdown.Rules.DemoControlFeel.FixedCamera",
        "Lockdown.Rules.DemoControlFeel.OwnerCorrectionSmoothing",
        "Lockdown.Rules.DemoControlFeel.OwnerWalkLead",
        "Lockdown.Rules.DemoControlFeel.PredictedMoveIdentity",
        "Lockdown.Rules.HUDFrameDiagnostics",
        "Lockdown.Rules.HUDRestTimeline",
        "Lockdown.Rules.HUDPacingView",
        "Lockdown.Rules.HUDBuildGate",
        "Lockdown.Rules.HUDCardFaces",
        "Lockdown.Rules.HUDChoicesFold",
        "Lockdown.Rules.HUDFieldRewardNotices",
        "Lockdown.Rules.HUDFlowSmoothness",
        "Lockdown.Rules.HUDLiveSkillTooltip",
        "Lockdown.Rules.HUDDevTestPanel",
        "Lockdown.Rules.HUDTermsGlossary",
        "Lockdown.Rules.IssuedCommandLiveness",
        "Lockdown.Rules.LocalControlRegistryIsolation",
        "Lockdown.Rules.LocalDisplayBorderlessOnly",
        "Lockdown.Rules.LocalDisplayProductDefaults",
        "Lockdown.Rules.LocalDisplayNativeSaveFlush",
        "Lockdown.Rules.LocalDisplayPersistenceReadback",
        "Lockdown.Rules.LocalDisplayRenderScale",
        "Lockdown.Rules.LocalSettingsPersistence",
        "Lockdown.Rules.LocalSettingsAtomicReplaceFailure",
        "Lockdown.Rules.LocalSettingsCameraPanSpeed",
        "Lockdown.Rules.LocalSettingsCombatFeedback",
        "Lockdown.Rules.LocalSettingsMasterVolume",
        "Lockdown.Rules.LocalSettingsMusicVolume",
        "Lockdown.Rules.LocalSettingsMetadataReadFailure",
        "Lockdown.Rules.LocalSettingsRejectionAndRecovery",
        "Lockdown.Rules.LocalSettingsMinimapOrientation",
        "Lockdown.Rules.LocalSettingsQuickCast",
        "Lockdown.Rules.LocalSettingsAutoAttackAfterCast",
        "Lockdown.Rules.LocalSettingsDashMigration",
        "Lockdown.Rules.LocalSettingsTravelFlush",
        "Lockdown.Rules.Minimap.CameraUp",
        "Lockdown.Rules.Minimap.FacingUp",
        "Lockdown.Rules.Minimap.NotMirrored",
        "Lockdown.Rules.Minimap.NorthFixed",
        "Lockdown.Rules.Minimap.RoundTrip",
        "Lockdown.Rules.Minimap.FitsFrame",
        "Lockdown.Rules.Minimap.WholeGround",
        "Lockdown.Rules.Minimap.Regions",
        "Lockdown.Rules.Minimap.StaticInvalidation",
        "Lockdown.Rules.Minimap.CoverageTexture",
        "Lockdown.Rules.ViewPrivacySchema",
        "Lockdown.Rules.WorldFeedback.Priming",
        "Lockdown.Rules.WorldFeedback.OwnDamageAndHeal",
        "Lockdown.Rules.WorldFeedback.Shield",
        "Lockdown.Rules.WorldFeedback.VisibleUnits",
        "Lockdown.Rules.WorldFeedback.RewardsAndLevel",
        "Lockdown.Rules.WorldFeedback.Kill",
        "Lockdown.Rules.WorldFeedback.Text",
        "Lockdown.Rules.WorldFeedback.Casts",
        "Lockdown.Rules.WorldFeedback.Reactions",
        "Lockdown.Rules.WorldFeedback.ChainEnd",
        "Lockdown.Rules.WorldLabels.CampMemberName",
        "Lockdown.Rules.WorldLabels.ContenderName",
        "Lockdown.Rules.WorldLabels.StatusLine",
        "Lockdown.Rules.WorldLabels.Whitelist",
        "Lockdown.Rules.WorldLabels.HealthBar",
        "Lockdown.Rules.WorldLabels.OwnBars",
        "Lockdown.Rules.WorldLabels.OwnStatusIcons",
        "Lockdown.Rules.WorldLabels.SegmentedTrail",
        # Spec §16 P2: multiplicative damage, the chain guard, card acquisition, one rule per card and the DEV samples.
        "Lockdown.Rules.BuildBlueprint.Cards",
        # The auto-empower experiment (EMPOWER.*).
        "Lockdown.Rules.Combat.Empower.Processors",
        "Lockdown.Rules.Combat.Empower.ThresholdAndCost",
        "Lockdown.Rules.Combat.Empower.HostCommand",
        "Lockdown.Rules.Combat.Empower.AutoHost",
        "Lockdown.Rules.Combat.Empower.ChainNoMomentum",
        "Lockdown.Rules.Combat.Empower.Shapes",
        "Lockdown.Rules.Combat.Empower.Punch",
        "Lockdown.Rules.Combat.Empower.Forms",
        "Lockdown.Rules.Combat.Empower.GrabAll",
        "Lockdown.Rules.Combat.Empower.Pierce",
        "Lockdown.Rules.Combat.Empower.Ground",
        "Lockdown.Rules.Combat.Empower.CordonTouch",
        "Lockdown.Rules.Combat.Empower.ShieldBurstSerial",
        "Lockdown.Rules.Combat.Cards.A01",
        "Lockdown.Rules.Combat.Cards.A02",
        "Lockdown.Rules.Combat.Cards.A03",
        "Lockdown.Rules.Combat.Cards.A04",
        "Lockdown.Rules.Combat.Cards.A06",
        "Lockdown.Rules.Combat.Cards.A09",
        "Lockdown.Rules.Combat.Cards.A11",
        "Lockdown.Rules.Combat.Cards.A12",
        "Lockdown.Rules.Combat.Cards.A12A09NoFeedback",
        "Lockdown.Rules.Combat.Cards.A12SweepKeepsFocus",
        "Lockdown.Rules.Combat.Cards.A14",
        "Lockdown.Rules.Combat.Cards.D01",
        "Lockdown.Rules.Combat.Cards.D02",
        "Lockdown.Rules.Combat.Cards.D03",
        "Lockdown.Rules.Combat.Cards.D05",
        "Lockdown.Rules.Combat.Cards.D06",
        "Lockdown.Rules.Combat.Cards.D10",
        "Lockdown.Rules.Combat.Cards.D11",
        "Lockdown.Rules.Combat.Cards.D10D11Order",
        "Lockdown.Rules.Combat.Cards.K01",
        "Lockdown.Rules.Combat.Cards.K02",
        "Lockdown.Rules.Combat.Cards.K04",
        "Lockdown.Rules.Combat.Cards.K06",
        "Lockdown.Rules.Combat.Cards.K08",
        "Lockdown.Rules.Combat.Cards.K09",
        "Lockdown.Rules.Combat.Cards.K12",
        "Lockdown.Rules.Combat.Cards.K13",
        "Lockdown.Rules.Combat.Cards.K15",
        "Lockdown.Rules.Combat.Cards.K16",
        "Lockdown.Rules.Combat.Cards.K17",
        "Lockdown.Rules.Combat.Cards.K25",
        "Lockdown.Rules.Combat.Cards.MedalSkill",
        "Lockdown.Rules.Combat.Cards.MedalBody",
        "Lockdown.Rules.Combat.Cards.Y01",
        "Lockdown.Rules.Combat.Cards.Y02",
        "Lockdown.Rules.Combat.Cards.Y03",
        "Lockdown.Rules.Combat.Cards.Y04",
        "Lockdown.Rules.Combat.Cards.Y05",
        "Lockdown.Rules.Combat.Cards.Y07",
        "Lockdown.Rules.Combat.Cards.Y08",
        "Lockdown.Rules.Combat.Cards.Y09",
        "Lockdown.Rules.Combat.Cards.Y10",
        "Lockdown.Rules.Combat.Cards.Y13",
        "Lockdown.Rules.Combat.Cards.Y14",
        "Lockdown.Rules.Combat.Cards.Y15",
        "Lockdown.Rules.Combat.Cards.Y16",
        "Lockdown.Rules.Combat.Cards.Y17",
        "Lockdown.Rules.Combat.Cards.Y19",
        "Lockdown.Rules.Combat.Cards.Y20",
        "Lockdown.Rules.Combat.Cards.Y12",
        "Lockdown.Rules.Combat.Cards.Y23",
        "Lockdown.Rules.Combat.Cards.A05",
        "Lockdown.Rules.Combat.Cards.A07",
        "Lockdown.Rules.Combat.Cards.A08",
        "Lockdown.Rules.Combat.Cards.A10",
        "Lockdown.Rules.Combat.Cards.A13",
        "Lockdown.Rules.Combat.Cards.K03",
        "Lockdown.Rules.Combat.Cards.K05",
        "Lockdown.Rules.Combat.Cards.K07",
        "Lockdown.Rules.Combat.Cards.K10",
        "Lockdown.Rules.Combat.Cards.K11",
        "Lockdown.Rules.Combat.Cards.K14",
        "Lockdown.Rules.Combat.Cards.K18",
        "Lockdown.Rules.Combat.Cards.D07",
        "Lockdown.Rules.Combat.Cards.D08",
        "Lockdown.Rules.Combat.AdaptiveAndKeystones",
        "Lockdown.Rules.Combat.Cards.Y06",
        "Lockdown.Rules.Combat.Cards.Y18",
        "Lockdown.Rules.Combat.Cards.Y24",
        "Lockdown.Rules.Combat.Cards.Y29",
        "Lockdown.Rules.Growth.Shop.Stock",
        "Lockdown.Rules.Growth.Shop.Buy",
        "Lockdown.Rules.Growth.Blueprint.Sell",
        "Lockdown.Rules.Growth.Shop.Refresh",
        "Lockdown.Rules.Growth.Shop.SkipPoints",
        "Lockdown.Rules.Growth.ElementDrops",
        "Lockdown.Rules.Combat.Chain.Key",
        "Lockdown.Rules.Combat.Cards.Y21",
        "Lockdown.Rules.Combat.Cards.Y22",
        "Lockdown.Rules.Combat.Cards.Y25",
        "Lockdown.Rules.Combat.Cards.Y26",
        "Lockdown.Rules.Combat.Cards.Y27",
        "Lockdown.Rules.Combat.Cards.Y28",
        "Lockdown.Rules.Combat.Cards.U01",
        "Lockdown.Rules.Combat.Cards.U02",
        "Lockdown.Rules.Combat.Cards.U03",
        "Lockdown.Rules.Combat.Cards.U04",
        "Lockdown.Rules.Combat.Cards.U05",
        "Lockdown.Rules.Combat.Cards.U05ReleaseRange",
        "Lockdown.Rules.Combat.Cards.U06",
        "Lockdown.Rules.Combat.Cards.U08",
        "Lockdown.Rules.Combat.Cards.U09",
        "Lockdown.Rules.Combat.Cards.U10",
        "Lockdown.Rules.Combat.Cards.U11",
        "Lockdown.Rules.Combat.Cards.U12",
        "Lockdown.Rules.Combat.Cards.U13",
        "Lockdown.Rules.Combat.Cards.U14",
        "Lockdown.Rules.Combat.Cards.U15",
        "Lockdown.Rules.Combat.Cards.U16",
        "Lockdown.Rules.Combat.Skills.Issue345",
        "Lockdown.Rules.Combat.Skills.VectorCast",
        "Lockdown.Rules.Combat.Cards.OwnerStacks",
        "Lockdown.Rules.Combat.Skills.CordonBoost",
        "Lockdown.Rules.Combat.Skills.CordonWidth",
        "Lockdown.Rules.Combat.Skills.FrenzyThirdWave",
        "Lockdown.Rules.Combat.Skills.CommitWindups",
        "Lockdown.Rules.Combat.Skills.InterruptedCommitCooldown",
        "Lockdown.Rules.DemoBuildPrimitives.AgencyPrototype",
        "Lockdown.Rules.DemoBuildPrimitives.PotDelayPrototype",
        "Lockdown.Rules.DemoSkillExpansion.CommitTell",
        "Lockdown.Rules.DemoCombatPrimitives.AgencyMeter",
        "Lockdown.Rules.Combat.Chain.Guard",
        "Lockdown.Rules.Combat.Damage.FactorProduct",
        "Lockdown.Rules.Combat.Damage.SameCardAdds",
        "Lockdown.Rules.Combat.Damage.TechCap",
        "Lockdown.Rules.DemoContent.CardCatalog",
        "Lockdown.Rules.DemoFieldReward.CardOffer",
        "Lockdown.Rules.DemoFieldReward.BuildCardOffer",
        "Lockdown.Rules.Dev.BreakoutPresets",
        "Lockdown.Rules.Growth.Cards.Capacity",
        "Lockdown.Rules.Growth.Delivery.Slots",
        "Lockdown.Rules.Growth.Delivery.Swap",
        "Lockdown.Rules.Growth.Delivery.DefaultLoadout",
        "Lockdown.Rules.Growth.Cards.Duplicates",
        "Lockdown.Rules.Growth.Cards.Offer",
        "Lockdown.Rules.Growth.Cards.Reroll",
    }
)


# The data-import group: each test imports the exported fixture cases through the native importer and together they
# take most of a full run. CIChangeScope.py decides from the changed files whether a change can affect them.
IMPORT_TESTS = frozenset(
    {
        "Lockdown.Rules.DemoContent.AtomicAssetRoundTrip",
        "Lockdown.Rules.DemoContent.StrictRefusal",
        "Lockdown.Rules.DemoContent.TypedProjection",
        "Lockdown.Rules.DemoWorld.AtomicAssetRoundTrip",
        "Lockdown.Rules.DemoWorld.TypedProjection",
    }
)
assert IMPORT_TESTS <= REQUIRED_TESTS


def fixture_profile(selected):
    """Only the import tests need the complete valid/refusal fixture matrix."""
    return "full" if frozenset(selected) & IMPORT_TESTS else "runtime"

# UE keeps its whole command line in a fixed buffer (16384 characters); stay well inside it.
MAX_FILTER_CHARS = 8000
REGISTRATION = re.compile(r'IMPLEMENT_\w+_AUTOMATION_TEST\s*\(\s*\w+\s*,\s*"(Lockdown\.Rules\.[^"]+)"')


def registered_tests(root=ROOT):
    """Every Lockdown.Rules test registered in the native source, as written in its registration macro."""
    names = []
    for source in sorted((Path(root) / "Source").rglob("*.cpp")):
        names.extend(REGISTRATION.findall(source.read_text(encoding="utf-8-sig")))
    return names


def check_registrations(root=ROOT):
    """A narrowed run cannot see an unregistered or unlisted test, so the source must list exactly REQUIRED_TESTS."""
    names = registered_tests(root)
    duplicates = sorted({name for name in names if names.count(name) > 1})
    missing = REQUIRED_TESTS - set(names)
    unlisted = set(names) - REQUIRED_TESTS
    if duplicates or missing or unlisted:
        raise ValueError(
            "Native registrations differ from REQUIRED_TESTS; "
            f"duplicates={duplicates}, not registered={sorted(missing)}, not in REQUIRED_TESTS={sorted(unlisted)}"
        )


def select_tests(prefixes=(), skip_import=False):
    """The required tests a run must report: those under any of `prefixes` (all when none), less IMPORT_TESTS when
    `skip_import`."""
    for prefix in prefixes:
        if not isinstance(prefix, str) or not (prefix == SUITE or prefix.startswith(SUITE + ".")) \
                or re.search(r"[\s+^$,\"]", prefix):
            raise ValueError(f"Filter must be a plain {SUITE} test path prefix: {prefix!r}")
        if not any(name.startswith(prefix) for name in REQUIRED_TESTS):
            raise ValueError(f"Filter {prefix} matches no required test")
    selected = frozenset(
        name for name in REQUIRED_TESTS
        if (not prefixes or any(name.startswith(prefix) for prefix in prefixes))
        and not (skip_import and name in IMPORT_TESTS)
    )
    if not selected:
        raise ValueError("The filter leaves no test to run")
    return selected


def automation_filter(selected):
    """The `Automation RunTests` argument that runs exactly `selected`. UE matches each '+'-joined term against the full
    test path: '^' anchors it at the start and '$' at the end. A whole name group is one term when it leaves nothing
    out."""
    selected = frozenset(selected)
    if not selected <= REQUIRED_TESTS:
        raise ValueError(f"Not required tests: {sorted(selected - REQUIRED_TESTS)}")
    if selected == REQUIRED_TESTS:
        return SUITE
    left_out = REQUIRED_TESTS - selected
    terms = set()
    for name in selected:
        parts = name.split(".")
        term = f"^{name}$"
        for depth in range(3, len(parts)):
            group = ".".join(parts[:depth]) + "."
            if not any(other.startswith(group) for other in left_out):
                term = "^" + group
                break
        terms.add(term)
    result = "+".join(sorted(terms))
    if len(result) > MAX_FILTER_CHARS:
        raise ValueError(f"The test filter needs {len(result)} characters, more than the {MAX_FILTER_CHARS} allowed")
    return result


def failure_details(report, max_tests=20, max_errors=5):
    """Name each unsuccessful test with its first errors so a gate log identifies the failure without the artifact."""
    lines = []
    tests = [test for test in report.get("tests") or [] if isinstance(test, dict) and test.get("state") != "Success"]
    for test in tests[:max_tests]:
        lines.append(f"  {test.get('fullTestPath', '<unnamed>')} [{test.get('state', 'unknown')}]")
        errors = [entry for entry in test.get("entries") or []
                  if isinstance(entry, dict) and (entry.get("event") or {}).get("type") == "Error"]
        for entry in errors[:max_errors]:
            where = entry.get("filename") or ""
            if where and entry.get("lineNumber"):
                where = f" ({Path(where).name}:{entry['lineNumber']})"
            elif where:
                where = f" ({Path(where).name})"
            lines.append(f"    {entry['event'].get('message', '').strip()}{where}")
        if len(errors) > max_errors:
            lines.append(f"    ... {len(errors) - max_errors} more errors")
    if len(tests) > max_tests:
        lines.append(f"  ... {len(tests) - max_tests} more unsuccessful tests")
    return "\n" + "\n".join(lines) if lines else ""


def check_report(report, expected=REQUIRED_TESTS):
    if not isinstance(report, dict):
        raise ValueError("Automation report must be an object")
    for field in ("failed", "notRun", "inProcess", "succeeded"):
        value = report.get(field)
        if isinstance(value, float) and value.is_integer():
            value = int(value)
        if type(value) is not int or value < 0:
            raise ValueError(f"Missing or invalid automation counter: {field}")
        if field != "succeeded" and value:
            raise ValueError(f"Automation has {field} tests: {value}{failure_details(report)}")
    tests = report.get("tests")
    if not isinstance(tests, list):
        raise ValueError("Missing or invalid automation test results")
    seen = set()
    for test in tests:
        if not isinstance(test, dict):
            raise ValueError("Invalid automation test result")
        name = test.get("fullTestPath")
        if not isinstance(name, str) or not name:
            raise ValueError("Automation result has no fullTestPath")
        if name in seen:
            raise ValueError(f"Duplicate automation result: {name}")
        seen.add(name)
        if test.get("state") != "Success":
            raise ValueError(f"Automation test did not succeed: {name}{failure_details(report)}")
    missing = expected - seen
    unexpected = seen - expected
    if missing or unexpected:
        raise ValueError(
            "Automation test set differs from the required registrations; "
            f"missing={sorted(missing)}, unexpected={sorted(unexpected)}"
        )
    return len(seen)


def main():
    parser = argparse.ArgumentParser(description=__doc__.splitlines()[0])
    parser.add_argument("report", type=Path, nargs="?", help="automation index.json to check")
    parser.add_argument("--prefix", action="append", default=[], help="only tests whose path starts with this; repeatable")
    parser.add_argument("--skip-import", action="store_true", help="leave out the data-import group")
    parser.add_argument("--plan", action="store_true", help="print the automation filter as JSON instead of checking")
    args = parser.parse_args()
    if bool(args.plan) == bool(args.report):
        parser.error("give either a report or --plan")
    try:
        expected = select_tests(args.prefix, args.skip_import)
        if expected != REQUIRED_TESTS:
            check_registrations()
        if args.plan:
            print(json.dumps({"filter": automation_filter(expected), "count": len(expected),
                              "required": len(REQUIRED_TESTS), "partial": bool(args.prefix),
                              "skipped_import": sorted(IMPORT_TESTS - expected) if args.skip_import else [],
                              "fixture_profile": fixture_profile(expected)}))
            return
        with args.report.open(encoding="utf-8-sig") as stream:
            count = check_report(json.load(stream), expected)
    except (OSError, ValueError) as error:
        parser.exit(1, f"Invalid rule report {args.report or 'plan'}: {error}\n")
    if args.prefix:
        print(f"PARTIAL RUN, NOT A GATE: {count} of {len(REQUIRED_TESTS)} required native rule tests succeeded "
              f"(filter {' '.join(args.prefix)}).")
    elif args.skip_import:
        print(f"All {count} required native rule tests outside the data-import group succeeded; "
              f"the {len(IMPORT_TESTS)} data-import tests did not run.")
    else:
        print(f"All {count} required native rule tests succeeded.")


if __name__ == "__main__":
    main()
