#include "UI/LDHUDModel.h"
#include "Combat/LDFlightPath.h"
#include "UI/LDBuildPin.h"
#include "UI/LDHUD.h"
#include "UI/LDHUDStyle.h"
#include "Combat/LDMomentum.h"
#include "Development/LDCampGrowth.h"
#include "UI/LDChoicesPanel.h"
#include "Combat/LDChainRules.h"
#include "Combat/LDDamageRecap.h"
#include "Combat/LDCombatElements.h"
#include "Combat/LDSkillCraft.h"
#include "UI/LDBlueprintPanel.h"
#include "Development/LDDemoCardText.h"
#include "UI/LDTerms.h"
#include "UI/LDUIIcons.h"
#include "UI/LDDevTestPanel.h"
#include "UI/LDFirstMatchGuide.h"
#include "Development/LDDevTestProtocol.h"
#include "Development/LDProgressionRules.h"
#include "Development/LDGrowthProtocol.h"
#include "Combat/LDCombatTypes.h"
#include "UI/LDMinimap.h"
#include "UI/LDWorldFeedback.h"
#include "UI/LDWidgets.h"
#include "UI/LDResultBuild.h"
#include "UI/LDWorkshopModel.h"
#include "UI/LDWorkshop.h"
#include "Components/CanvasPanelSlot.h"
#include "UI/LDStatBar.h"
#include "Framework/LDDemoEntry.h"
#include "Character/LDHumanoidVisualComponent.h"
#include "Character/LDHitVfx.h"
#include "Character/LDImpactFx.h"
#include "Character/LDCastLook.h"
#include "Audio/LDAudioFeel.h"
#include "Character/LDActionMotion.h"
#include "Character/LDHitFeel.h"
#include "Combat/LDAttributeProjection.h"
#include "Combat/LDCombatSourceRules.h"
#include "Combat/LDMilestones.h"
#include "Combat/LDTacticalRules.h"
#include "Development/LDDemoContentDefinitions.h"
#include "Development/LDDemoContentIds.h"
#include "Development/LDSkillGrowth.h"
#include "Misc/AutomationTest.h"
#include "Misc/ScopeExit.h"
#include "Algo/AllOf.h"
#include "Algo/Count.h"
#include "LDTestApprovedDisplay.h"
#include "LDTestApprovedFixture.h"
#include "Development/LDDemoContentCatalog.h"
#include "Framework/LDPacingTypes.h"
#include "Framework/LDFieldRewardEvents.h"
#include "Engine/Texture2D.h"
#include "Blueprint/WidgetTree.h"
#include "Components/Image.h"
#include "Components/Border.h"
#include "Components/HorizontalBox.h"
#include "Components/Overlay.h"
#include "Components/OverlaySlot.h"
#include "Components/RichTextBlock.h"
#include "Components/ScaleBox.h"
#include "Components/ScrollBox.h"
#include "Components/SizeBox.h"
#include "Components/TextBlock.h"
#include "Components/VerticalBox.h"
#include "Engine/World.h"
#include "Framework/LDCaptureTypes.h"
#include "Framework/Application/SlateApplication.h"
#include "Input/HittestGrid.h"
#include "Widgets/SWindow.h"
#include <limits>
#if WITH_DEV_AUTOMATION_TESTS
namespace
{
// A private table id keeps the fixture away from the real DemoContent display table. Its names are the approved
// catalog's (#111), so expectations read them through HudName instead of repeating them.
const FName HudFixtureTable(TEXT("LDHUDRulesDisplayFixture"));
const TCHAR* const HudFixtureIds[]={TEXT("root"),TEXT("shield"),TEXT("respawn_protection"),TEXT("camp_returning"),TEXT("monster_guardian")};
TMap<FString,FString> HudFixtureNames;
FString HudName(const TCHAR* Id)
{
    const FString* Name=HudFixtureNames.Find(Id);
    return Name?*Name:FString(Id);
}
FLDDemoContentDefinitions HudFixtureContent()
{
    FLDDemoContentDefinitions Content;
    for(const TCHAR* Id:HudFixtureIds)
    {FLDDemoDisplayDefinition Display;Display.Id=Id;Display.Namespace=HudFixtureTable.ToString();Display.NameKey=FString(Id)+TEXT(".name");Display.DescriptionKey=FString(Id)+TEXT(".description");Display.IconId=FString(TEXT("icon_"))+Id;Content.Display.Add(Display);}
    FLDDemoMonsterDefinition Monster;Monster.Id=TEXT("monster_guardian");Monster.NativeId=uint8(ELDDemoMonsterId::MonsterGuardian);Content.Monsters.Add(Monster);
    return Content;
}
}
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FLDHUDPaintOpacityTest,"Lockdown.Rules.HUDPaintOpacity",EAutomationTestFlags::EditorContext|EAutomationTestFlags::EngineFilter)
bool FLDHUDPaintOpacityTest::RunTest(const FString& Parameters)
{
    if(!FSlateApplication::IsInitialized())
    {
        AddError(TEXT("The Slate application is required to exercise the paint layer."));
        return false;
    }
    ULDPaintLayer* Layer=NewObject<ULDPaintLayer>();
    Layer->Painter=[](const LDUIPaint::FContext& Paint)
    {
        const FBox2D Box(FVector2D(8,8),FVector2D(72,72));
        Paint.Shape(Paint.Layer,LDUIShapes::EShape::Rounded,Box,5.f,LDUIPaint::FFill::Solid(FLinearColor(1,1,1,.8f)));
        Paint.Edge(Paint.Layer+1,LDUIShapes::EShape::Rounded,Box,5.f,FLinearColor(1,1,1,.6f),2.f);
        Paint.WithOpacity(.5f).Tile(Paint.Layer+2,Box,1,LDUIPaint::ETileState::Normal,nullptr);
    };
    const TSharedRef<SWidget> Slate=Layer->TakeWidget();
    Layer->SetRenderOpacity(.5f);
    FHittestGrid HitTest;
    FSlateWindowElementList Draw{TSharedPtr<SWindow>()};
    const FGeometry Geometry=FGeometry::MakeRoot(FVector2D(80,80),FSlateLayoutTransform());
    FWidgetStyle ParentStyle;ParentStyle.BlendOpacity(.5f);
    Slate->Paint(FPaintArgs(nullptr,HitTest,FVector2D::ZeroVector,0.,0.f),Geometry,FSlateRect(0,0,80,80),Draw,0,ParentStyle,true);

    const auto& Gradients=Draw.GetUncachedDrawElements().Get<(uint8)EElementType::ET_Gradient>();
    TestTrue(TEXT("The layer paints the panel gradient"),!Gradients.IsEmpty()&&!Gradients[0].GradientStops.IsEmpty());
    if(!Gradients.IsEmpty()&&!Gradients[0].GradientStops.IsEmpty())
    {
        TestTrue(TEXT("A panel surface inherits parent and layer opacity"),FMath::IsNearlyEqual(Gradients[0].GradientStops[0].Color.A,.2f,.001f));
    }
    const auto& Meshes=Draw.GetUncachedDrawElements().Get<(uint8)EElementType::ET_CustomVerts>();
    TestTrue(TEXT("The edge and tile paint custom vertices"),Meshes.Num()>1);
    if(Meshes.Num()>1)
    {
        const auto MaxAlpha=[](const FSlateCustomVertsElement& Mesh)
        {
            uint8 Max=0;
            for(const FSlateVertex& Vertex:Mesh.Vertices){Max=FMath::Max(Max,Vertex.Color.A);}
            return Max;
        };
        TestTrue(TEXT("The edge inherits parent and layer opacity"),FMath::Abs(int32(MaxAlpha(Meshes[0]))-38)<=1);
        bool bTileFaded=true;
        for(int32 Index=1;Index<Meshes.Num();++Index){bTileFaded&=MaxAlpha(Meshes[Index])<=33;}
        TestTrue(TEXT("The tile's local opacity also multiplies the inherited opacity"),bTileFaded);
    }
    return true;
}
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FLDHUDMaskTest,"Lockdown.Rules.HUDObservationBoundary",EAutomationTestFlags::EditorContext|EAutomationTestFlags::EngineFilter)
bool FLDHUDMaskTest::RunTest(const FString& Parameters)
{
    LDTestApprovedDisplay::FScopedTable FixtureNames;if(!FixtureNames.RegisterFixture(*this,HudFixtureTable,HudFixtureIds,HudFixtureNames)){return false;}
    const FLDDemoContentDefinitions Content=HudFixtureContent();
    FLDObservedUnitView Rival;Rival.Kind=ELDObservedUnitKind::Contender;Rival.AuthorizedFieldMask=LDObservation::ContenderFields;Rival.ContenderId=FGuid::NewGuid();Rival.Level=3;
    Rival.Health.CurrentP2=45001;Rival.Health.MaxP2=60000;Rival.MomentumBar=153;
    FLDObservedStatus Root;Root.StatusId=uint8(ELDDemoStatusId::Root);Root.ExpiresAtServerMs=12500;Rival.Statuses.Add(Root);
    FLDObservedStatus Protection;Protection.StatusId=uint8(ELDDemoStatusId::RespawnProtection);Protection.ExpiresAtServerMs=11500;Rival.Statuses.Add(Protection);
    const FString Shown=LDHUD::ObservedUnit(Rival,TEXT("玩家甲"),&Content,10.);
    auto Has=[](const FString& Text,const TCHAR* Label){return Text.Contains(Label,ESearchCase::CaseSensitive);};
    TestEqualSensitive(TEXT("Observed card renders exactly the SC-07 whitelist with Q/W/E and approved display names"),Shown,
        FString::Printf(TEXT("玩家甲 · 等级 3\n%s 451/600 · %s 60%%\n状态：%s 2.5 秒 · %s 1.5 秒\n技能：Q · W · E"),LDTerms::Health,LDTerms::Momentum,
            *HudName(TEXT("root")),*HudName(TEXT("respawn_protection"))));
    for(const TCHAR* Private:{LDTerms::Experience,TEXT("冷却"),TEXT("被动"),LDTerms::AttackDamage,LDTerms::Resist,TEXT("属性"),TEXT("98765")})
    {TestFalse(FString::Printf(TEXT("Observed card has no private category: %s"),Private),Has(Shown,Private));}
    TestTrue(TEXT("A contender missing from the public roster is not given an invented name"),LDHUD::ObservedUnit(Rival,FString(),&Content,10.).StartsWith(TEXT("未列名参赛者"),ESearchCase::CaseSensitive));
    FLDObservedUnitView Camp;Camp.Kind=ELDObservedUnitKind::CampMember;Camp.AuthorizedFieldMask=LDObservation::CampFields;Camp.CreatureId=uint8(ELDDemoMonsterId::MonsterGuardian);
    Camp.Health.CurrentP2=100;Camp.Health.MaxP2=200;FLDObservedStatus Returning;Returning.StatusId=uint8(ELDDemoStatusId::CampReturning);Camp.Statuses.Add(Returning);
    const FString CampShown=LDHUD::ObservedUnit(Camp,TEXT("Ignored"),&Content,0.);
    TestEqualSensitive(TEXT("Camp card renders exactly name, HP and public status"),CampShown,HudName(TEXT("monster_guardian"))+TEXT("\n")+LDTerms::Health+TEXT(" 1/2\n状态：")+HudName(TEXT("camp_returning")));
    TestFalse(TEXT("Camp card has no level, momentum or a contender name"),Has(CampShown,TEXT("等级"))||Has(CampShown,LDTerms::Momentum)||Has(CampShown,TEXT("Ignored")));
    const LDHUD::FObservedCard CampCard=LDHUD::ObservedCard(Camp,FString(),&Content,0.);
    TestTrue(TEXT("Card structure follows the authorized field mask"),!CampCard.bMomentum&&!CampCard.bActives&&CampCard.Health.bKnown);
    FString Text;
    // The missing-text path is a content error by design: it logs once per id and shows the stable id.
    AddExpectedMessage(TEXT("LD_HUD_DISPLAY_TEXT_MISSING hud_rules_fixture_without_text"),ELogVerbosity::Error,EAutomationExpectedMessageFlags::Contains,1,false);
    TestFalse(TEXT("A definition without display text is a content error"),LDHUD::ContentText(&Content,TEXT("hud_rules_fixture_without_text"),false,Text));
    TestEqualSensitive(TEXT("A missing display text shows the stable id, never a guessed name"),Text,FString(TEXT("hud_rules_fixture_without_text")));
    TestTrue(TEXT("A registered display text resolves through the DemoContent table"),LDHUD::ContentText(&Content,TEXT("root"),false,Text)&&Text==HudName(TEXT("root")));
    TestEqualSensitive(TEXT("Without approved content an observed creature id is reported, not named"),LDHUD::CreatureName(nullptr,2),FString(TEXT("未知野怪 #2")));
    TestEqualSensitive(TEXT("An unknown status id is reported, not named"),LDHUD::StatusName(&Content,200),FString(TEXT("未知状态 #200")));
    FLDLobbyView Lobby;FLDLobbyMember Member;Member.ContenderId=Rival.ContenderId;Member.Name=TEXT("玩家甲");Lobby.Members.Add(Member);
    TestEqualSensitive(TEXT("Roster names come from the public roster"),LDHUD::RosterName(Lobby,Rival.ContenderId),FString(TEXT("玩家甲")));
    TestTrue(TEXT("An unlisted contender has no invented roster name"),LDHUD::RosterName(Lobby,FGuid::NewGuid()).IsEmpty()&&LDHUD::RosterName(Lobby,FGuid()).IsEmpty());
    const FBox2D Ground(FVector2D(-5000,-5000),FVector2D(5000,5000));
    const LDMinimap::FView MapView=LDMinimap::MakeView(ELDMinimapOrientation::North,Ground,FVector2D(240,240),0.,false,0.);
    const FVector World(-1700,-1000,200);const FVector Back=LDMinimap::ToWorld(MapView,LDMinimap::ToFrame(MapView,World));
    TestTrue(TEXT("Map conversion round trips XY and deliberately grants no height or dynamic target"),MapView.IsValid()&&FVector::Dist2D(World,Back)<.001&&Back.Z==0);
    const FVector Edge=LDMinimap::ClampToGround(LDMinimap::ToWorld(MapView,FVector2D(5,-3)*MapView.FrameSize),Ground);
    TestTrue(TEXT("Map edge clamp stays inside the registered ground"),Edge.X>=Ground.Min.X&&Edge.X<Ground.Max.X&&Edge.Y>=Ground.Min.Y&&Edge.Y<Ground.Max.Y&&Edge.Z==0);
    return true;
}
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FLDHUDLifeStatusTest,"Lockdown.Rules.HUDLifeStatus",EAutomationTestFlags::EditorContext|EAutomationTestFlags::EngineFilter)
bool FLDHUDLifeStatusTest::RunTest(const FString& Parameters)
{
    FLDOwnerState Own;Own.LifePhase=ELDLifePhase::Alive;Own.ProtectedUntilMs=5000;
    TestEqualSensitive(TEXT("Protection counts down from the matching authority clock"),LDHUD::LifeStatus(Own,true,3000),FString(LDTerms::RespawnProtection)+TEXT(" 2.0 秒 · ")+LDTerms::ProtectionRule);
    TestEqualSensitive(TEXT("A live protection never reads zero before the clock reaches its deadline"),LDHUD::LifeStatus(Own,true,4999),FString(LDTerms::RespawnProtection)+TEXT(" 0.1 秒 · ")+LDTerms::ProtectionRule);
    TestEqualSensitive(TEXT("Protection ends once the authority clock reaches the deadline, before the field is cleared"),LDHUD::LifeStatus(Own,true,5000),FString(TEXT("存活")));
    TestEqualSensitive(TEXT("Without the matching clock protection time is unavailable, never local time or zero"),LDHUD::LifeStatus(Own,false,0),FString(LDTerms::RespawnProtection)+TEXT(" · 时间同步中"));
    TestEqualSensitive(TEXT("A time value is ignored while the clock is unavailable"),LDHUD::LifeStatus(Own,false,999999),FString(LDTerms::RespawnProtection)+TEXT(" · 时间同步中"));
    Own.ProtectedUntilMs=0;
    TestEqualSensitive(TEXT("No protection deadline needs no clock"),LDHUD::LifeStatus(Own,false,0),FString(TEXT("存活")));
    TestFalse(TEXT("A living owner has no death banner"),LDHUD::Death(Own,true,0).bVisible);
    Own.LifePhase=ELDLifePhase::Dead;Own.Match=2;Own.Life=3;Own.RespawnAtMs=12000;
    const FString Waiting=LDHUD::LifeStatus(Own,true,2350);
    TestEqualSensitive(TEXT("Respawn waits on the Lives deadline"),Waiting,FString(LDTerms::Dead)+TEXT(" · ")+LDTerms::RespawnWait+TEXT(" 9.7 秒"));
    TestFalse(TEXT("Death shows no growth loss"),Waiting.Contains(TEXT("损失")));
    TestEqualSensitive(TEXT("The respawn countdown reads zero only once the authority clock reaches it"),LDHUD::LifeStatus(Own,true,12000),FString(LDTerms::Dead)+TEXT(" · ")+LDTerms::RespawnWait+TEXT(" 0.0 秒"));
    TestEqualSensitive(TEXT("Respawn time without the matching clock is unavailable"),LDHUD::LifeStatus(Own,false,0),FString(LDTerms::Dead)+TEXT(" · ")+LDTerms::RespawnWait+TEXT("（时间同步中）"));
    FLDCombatOwnerView Combat;Combat.Generation=2;Combat.Life=3;Combat.RespawnDurationMs=10000;
    const LDHUD::FDeathView Death=LDHUD::Death(Own,true,2350,false,&Combat);
    TestTrue(TEXT("The death banner names the state and the countdown and keeps the build"),Death.bVisible&&Death.Title==LDTerms::DeathTitle&&Death.Countdown==LDTerms::RespawnIn(10));
    TestEqualSensitive(TEXT("The death view's numeral is the wait in whole seconds, rounded up"),Death.Seconds,FString(TEXT("10")));
    TestTrue(TEXT("Without the authority clock the death view has no numeral"),LDHUD::Death(Own,false,0).Seconds.IsEmpty());
    TestTrue(TEXT("The death ring uses the server's full wait and a compact clock"),
        Death.bWaiting&&Death.bProgressKnown&&FMath::IsNearlyEqual(Death.Progress,.965f)&&Death.Clock==TEXT("0:10"));
    TestEqual(TEXT("An early clock cannot make the ring exceed a full circle"),LDHUD::Death(Own,true,1000,false,&Combat).Progress,1.f);
    TestEqual(TEXT("A due or blocked respawn leaves an empty ring"),LDHUD::Death(Own,true,13000,false,&Combat).Progress,0.f);
    Combat.RespawnDurationMs=5000;
    TestEqual(TEXT("A different server-fixed wait uses its own duration"),LDHUD::Death(Own,true,9500,false,&Combat).Progress,.5f);
    Combat.RespawnDurationMs=10000;
    TestEqualSensitive(TEXT("The banner never invents a respawn time"),LDHUD::Death(Own,false,0).Countdown,FString(LDTerms::RespawnWait)+TEXT(" · 时间同步中"));
    TestFalse(TEXT("Without the authority clock there is no ring or compact clock"),
        LDHUD::Death(Own,false,0,false,&Combat).bProgressKnown||!LDHUD::Death(Own,false,0,false,&Combat).Clock.IsEmpty());
    Combat.Generation=1;
    TestFalse(TEXT("An old match cannot supply the death ring"),LDHUD::Death(Own,true,2350,false,&Combat).bProgressKnown);
    Combat.Generation=2;Combat.Life=2;
    TestFalse(TEXT("An old life cannot supply the death ring"),LDHUD::Death(Own,true,2350,false,&Combat).bProgressKnown);
    Combat.Life=3;Combat.bHasBody=true;
    TestFalse(TEXT("A living combat projection cannot supply the death ring"),LDHUD::Death(Own,true,2350,false,&Combat).bProgressKnown);
    Combat.bHasBody=false;Combat.RespawnDurationMs=0;
    TestFalse(TEXT("An unpublished duration cannot supply the death ring"),LDHUD::Death(Own,true,2350,false,&Combat).bProgressKnown);
    Combat.RespawnDurationMs=12001;
    TestFalse(TEXT("An impossible duration cannot supply the death ring"),LDHUD::Death(Own,true,2350,false,&Combat).bProgressKnown);
    Own.RespawnAtMs=0;
    TestEqualSensitive(TEXT("An eliminated finalist is never promised another respawn"),LDHUD::Death(Own,true,0,true).Countdown,FString(TEXT("终局出局 · 本局不再回场")));
    TestFalse(TEXT("An eliminated finalist does not automatically enter the death-wait workshop"),LDHUD::Death(Own,true,0,true).bWaiting);
    Own.bActive=true;
    TestTrue(TEXT("The Lives phase, not the legacy active flag, decides the line"),LDHUD::LifeStatus(Own,true,0).StartsWith(LDTerms::Dead,ESearchCase::CaseSensitive));
    Own.LifePhase=ELDLifePhase::Unspawned;TestEqualSensitive(TEXT("An unspawned contender is not shown alive"),LDHUD::LifeStatus(Own,true,0),FString(TEXT("等待出生")));
    Own.LifePhase=ELDLifePhase::Left;TestEqualSensitive(TEXT("A departed contender is not shown alive"),LDHUD::LifeStatus(Own,true,0),FString(TEXT("已离开本局")));
    Own.LifePhase=static_cast<ELDLifePhase>(200);TestEqualSensitive(TEXT("An unknown phase is reported, not shown alive"),LDHUD::LifeStatus(Own,true,0),FString(TEXT("生命状态未知")));
    return true;
}
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FLDHUDRegenDisplayTest,"Lockdown.Rules.HUDRegenDisplay",EAutomationTestFlags::EditorContext|EAutomationTestFlags::EngineFilter)
bool FLDHUDRegenDisplayTest::RunTest(const FString& Parameters)
{
    FLDOwnerState Own;Own.Match=2;Own.Life=3;Own.LifePhase=ELDLifePhase::Alive;
    FLDCombatOwnerView View;View.Generation=2;View.Life=3;View.bHasBody=true;
    View.HPP2=View.MaxHPP2=62000;View.MomentumP2=View.MaxMomentumP2=30000;
    View.HPRegenPerSec=2.5;
    TestEqualSensitive(TEXT("Full HP still displays regen capacity"),LDHUD::RegenText(Own,&View,true),FString(TEXT("+2.5/秒")));
    TestTrue(TEXT("Momentum has no steady rate to display"),LDHUD::RegenText(Own,&View,false).IsEmpty());
    View.HPP2=100;View.HPRegenPerSec=12.345;
    TestEqualSensitive(TEXT("Rate changes render to one decimal independent of HP deltas"),LDHUD::RegenText(Own,&View,true),FString(TEXT("+12.3/秒")));
    View.HPRegenPerSec=0;
    TestEqualSensitive(TEXT("A known zero is explicit"),LDHUD::RegenText(Own,&View,true),FString(TEXT("+0.0/秒")));View.HPRegenPerSec=12.345;
    TestTrue(TEXT("Missing projection does not invent zero"),LDHUD::RegenText(Own,nullptr,true).IsEmpty());
    View.Generation=1;TestTrue(TEXT("Old match is hidden"),LDHUD::RegenText(Own,&View,true).IsEmpty());View.Generation=2;
    View.Life=2;TestTrue(TEXT("Old life is hidden"),LDHUD::RegenText(Own,&View,true).IsEmpty());View.Life=3;
    Own.LifePhase=ELDLifePhase::Dead;TestTrue(TEXT("Death hides regen even with a lingering live view"),LDHUD::RegenText(Own,&View,true).IsEmpty());Own.LifePhase=ELDLifePhase::Alive;
    View.bHasBody=false;TestTrue(TEXT("Absent body hides regen"),LDHUD::RegenText(Own,&View,true).IsEmpty());View.bHasBody=true;
    View.HPP2=0;TestTrue(TEXT("Pending death hides regen"),LDHUD::RegenText(Own,&View,true).IsEmpty());View.HPP2=100;
    View.MaxHPP2=0;TestTrue(TEXT("Unknown HP maximum hides regen"),LDHUD::RegenText(Own,&View,true).IsEmpty());View.MaxHPP2=62000;
    View.HPRegenPerSec=std::numeric_limits<double>::quiet_NaN();TestTrue(TEXT("Nonfinite rate is hidden"),LDHUD::RegenText(Own,&View,true).IsEmpty());
    View.HPRegenPerSec=-1;TestTrue(TEXT("Malformed negative rate is hidden"),LDHUD::RegenText(Own,&View,true).IsEmpty());
    return true;
}
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FLDHUDOwnResourcesTest,"Lockdown.Rules.HUDOwnResources",EAutomationTestFlags::EditorContext|EAutomationTestFlags::EngineFilter)
bool FLDHUDOwnResourcesTest::RunTest(const FString& Parameters)
{
    const FString Health(LDTerms::Health),Momentum(LDTerms::Momentum),Experience(LDTerms::Experience);
    const LDHUD::FResourceView Shown=LDHUD::Resource(Health,12.34,100,true);
    TestTrue(TEXT("Live health rounds up so a living body never reads zero"),Shown.bKnown&&Shown.Text==Health+TEXT(" 13/100")&&FMath::IsNearlyEqual(Shown.Fraction,.1234f,.0001f));
    TestEqualSensitive(TEXT("Momentum rounds down so a cost never looks affordable early"),LDHUD::Resource(Momentum,7.9,30,false).Text,Momentum+TEXT(" 7/30"));
    const LDHUD::FResourceView Unset=LDHUD::Resource(Health,0,0,true);
    TestTrue(TEXT("An unprojected maximum is syncing, never 0/0"),!Unset.bKnown&&Unset.Text==Health+TEXT(" 同步中")&&Unset.Fraction==0.f);
    TestFalse(TEXT("A non-finite value is not shown as a resource"),LDHUD::Resource(Health,std::numeric_limits<double>::quiet_NaN(),100,true).bKnown);
    TestFalse(TEXT("A negative P2 value is not shown as a resource"),LDHUD::ResourceP2(Momentum,-1,100,false).bKnown);
    TestEqualSensitive(TEXT("P2 encodings are hundredths of a point"),LDHUD::ResourceP2(Health,59950,60000,true).Text,Health+TEXT(" 600/600"));
    const LDHUD::FLevelView Mid=LDHUD::Level(3,10,200,180,true,300);
    TestTrue(TEXT("Experience shows progress inside the current level"),Mid.Level==TEXT("等级 3")&&Mid.Experience==Experience+TEXT(" 20/120")&&FMath::IsNearlyEqual(Mid.Fraction,1.f/6.f,.0001f)&&!Mid.bMax);
    const LDHUD::FLevelView Cap=LDHUD::Level(10,10,1500,1440,false,0);
    TestTrue(TEXT("The level cap shows MAX instead of an eleventh threshold"),Cap.bMax&&Cap.Level==TEXT("等级 10")&&Cap.Experience==Experience+TEXT(" MAX"));
    {
        // FL-05: equal seats share a place; the winner never ties.
        const TArray<int32> Places=LDHUD::StandingPlaces({{true,2,1},{false,0,0},{false,0,0},{false,0,0}});
        TestTrue(TEXT("Seats tied on every key share their place"),Places==TArray<int32>({1,2,2,2}));
        TestTrue(TEXT("A real difference still separates places"),LDHUD::StandingPlaces({{false,1,0},{false,0,3},{false,0,3},{false,0,1}})==TArray<int32>({1,2,2,4}));
        TestTrue(TEXT("A winner and an equal non-winner do not tie"),LDHUD::StandingPlaces({{true,1,0},{false,1,0}})==TArray<int32>({1,2}));
        // FL-05: tied seats list by damage dealt, then seat, and still share their place.
        TArray<LDHUD::FStandingKey> Tied={{false,1,2,50.,0},{false,1,2,300.,1},{false,1,2,300.,2},{false,2,0,0.,3}};
        Tied.StableSort([](const LDHUD::FStandingKey& L,const LDHUD::FStandingKey& R){return LDHUD::StandsBefore(L,R);});
        TestTrue(TEXT("More damage lists first inside a tie, then the lower seat"),
            Tied[0].Seat==3&&Tied[1].Seat==1&&Tied[2].Seat==2&&Tied[3].Seat==0);
        TestTrue(TEXT("Damage does not split the shared place"),LDHUD::StandingPlaces(Tied)==TArray<int32>({1,2,2,2}));
    }
    const LDHUD::FLevelView CapPoints=LDHUD::Level(10,10,1500,1440,false,0,40,1);
    TestTrue(TEXT("At the cap the bar is the way to the next point XP still buys"),CapPoints.bMax&&CapPoints.Experience==Experience+TEXT(" 20/40 → +1 属性点")
        &&FMath::IsNearlyEqual(CapPoints.Fraction,.5f,.0001f));
    TestEqualSensitive(TEXT("Experience below the level threshold is a data error, not progress"),LDHUD::Level(3,10,100,180,true,300).Experience,Experience+TEXT("数据异常"));
    TestEqualSensitive(TEXT("An invalid level is not shown as level one"),LDHUD::Level(0,10,0,0,true,80).Level,FString(TEXT("等级 —")));
    TestEqualSensitive(TEXT("Zero remainder reads zero"),LDHUD::TenthsUp(0),FString(TEXT("0.0 秒")));
    TestEqualSensitive(TEXT("Any live remainder reads at least a tenth"),LDHUD::TenthsUp(1),FString(TEXT("0.1 秒")));
    TestEqualSensitive(TEXT("Remainders round up to the next tenth"),LDHUD::TenthsUp(101),FString(TEXT("0.2 秒")));
    TestEqualSensitive(TEXT("Development names the phase"),LDHUD::PhaseLine(ELDMatchPhase::Development),FString(LDTerms::Development));
    TestEqualSensitive(TEXT("#198: a rest has its own phase line"),LDHUD::PhaseLine(ELDMatchPhase::Rest),FString(LDTerms::RestPhase));
    TestTrue(TEXT("An authority fault is stated explicitly"),LDHUD::PhaseLine(ELDMatchPhase::Faulted).Contains(TEXT("故障")));
    return true;
}
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FLDHUDActionViewTest,"Lockdown.Rules.HUDActionView",EAutomationTestFlags::EditorContext|EAutomationTestFlags::EngineFilter)
bool FLDHUDActionViewTest::RunTest(const FString& Parameters)
{
    LDHUD::FActionContext Context;Context.KeyLabel=TEXT("Q");Context.bOwnContext=true;Context.bPlaying=true;Context.bAlive=true;Context.bClock=true;Context.NowMs=4800;Context.bMomentumKnown=true;Context.MomentumP2=10000;
    LDHUD::FActionInput Bolt;Bolt.Slot=LDHUD::EActionSlot::Q;Bolt.bProjected=true;Bolt.bHasSource=true;Bolt.Name=TEXT("技能甲");Bolt.MomentumCostP2=5000;
    LDHUD::FActionView View=LDHUD::Action(Bolt,Context);
    TestTrue(TEXT("A ready learned active can be sent and shows its name without a skill level"),View.bCanSubmitIntent&&View.ExecutionBlocks==0&&View.State==TEXT("就绪")&&View.Name==TEXT("技能甲"));
    Bolt.ReadyAtMs=8000;Bolt.CooldownMs=8000;View=LDHUD::Action(Bolt,Context);
    TestTrue(TEXT("Cooldown is an execution limit with its own track remainder"),(View.ExecutionBlocks&LDHUD::ActionCooldown)&&View.State==TEXT("冷却 3.2 秒")&&View.CooldownRemainingMs==3200&&FMath::IsNearlyEqual(View.CooldownFraction,.4f,.0001f));
    TestTrue(TEXT("Cooldown does not suppress the explicit intent"),View.bCanSubmitIntent);
    Context.MomentumP2=4000;View=LDHUD::Action(Bolt,Context);
    TestTrue(TEXT("Several limits are all reported while the state shows the first"),(View.ExecutionBlocks&LDHUD::ActionCooldown)&&(View.ExecutionBlocks&LDHUD::ActionMomentum)&&View.State.StartsWith(TEXT("冷却")));
    Bolt.ReadyAtMs=0;View=LDHUD::Action(Bolt,Context);
    TestTrue(TEXT("Short momentum greys and explains without blocking the intent"),View.State==LDTerms::MomentumShort()&&View.bCanSubmitIntent);
    Context.MomentumP2=10000;
    LDHUD::FActionInput Empty;Empty.Slot=LDHUD::EActionSlot::W;Empty.bProjected=true;View=LDHUD::Action(Empty,Context);
    TestTrue(TEXT("An empty learned slot is an explicit EmptySource attempt, still sent, and unnamed"),View.Name.IsEmpty()&&(View.ExecutionBlocks&LDHUD::ActionEmpty)&&View.bCanSubmitIntent);
    {
        // UI-11: an open empty slot's popup teaches no key; a locked one names the rest that opens it.
        LDHUD::FActionContext SlotContext=Context;SlotContext.BuildKey=TEXT("B");
        TestTrue(TEXT("An open empty slot's popup has no body"),LDHUD::ActionDetail(View,Empty,SlotContext,nullptr).Body.IsEmpty());
        SlotContext.UnlockRest=1;
        TestEqualSensitive(TEXT("A locked empty slot names the rest that opens it"),LDHUD::ActionDetail(View,Empty,SlotContext,nullptr).Body,FString(TEXT("R1 休息时解锁这个技能槽")));
    }
    Empty.Slot=LDHUD::EActionSlot::Dash;View=LDHUD::Action(Empty,Context);
    TestTrue(TEXT("An unbound dash says it is unavailable and is still sent"),View.Name==FString(LDTerms::Dash)+TEXT("不可用")
        &&View.State==View.Name&&(View.ExecutionBlocks&LDHUD::ActionEmpty)&&View.bCanSubmitIntent);
    Bolt.bControlled=true;View=LDHUD::Action(Bolt,Context);
    TestTrue(TEXT("A control limit is explained"),(View.ExecutionBlocks&LDHUD::ActionControlled)&&View.State==TEXT("受控制无法使用"));
    Bolt.bControlled=false;Bolt.ServerBlock=TEXT("目标不可用");View=LDHUD::Action(Bolt,Context);
    TestTrue(TEXT("A published server reason is shown as display only"),(View.ExecutionBlocks&LDHUD::ActionServer)&&View.State==TEXT("目标不可用")&&View.bCanSubmitIntent);
    Bolt.ServerBlock.Reset();Bolt.ReadyAtMs=8000;Context.bClock=false;View=LDHUD::Action(Bolt,Context);
    TestTrue(TEXT("Without the authority clock a cooldown is syncing, never ready"),(View.ExecutionBlocks&LDHUD::ActionUnsynced)&&View.State==TEXT("冷却时间同步中"));
    Context.bClock=true;Bolt.ReadyAtMs=0;
    LDHUD::FActionInput Unprojected=Bolt;Unprojected.bProjected=false;View=LDHUD::Action(Unprojected,Context);
    TestTrue(TEXT("Without the owner combat projection nothing is guessed or sent"),!View.bCanSubmitIntent&&View.State==TEXT("未同步"));
    Context.bAlive=false;View=LDHUD::Action(Bolt,Context);
    TestTrue(TEXT("A dead owner cannot send combat intents"),!View.bCanSubmitIntent&&View.State==LDTerms::Dead);
    Context.bAlive=true;Context.bInputCaptured=true;View=LDHUD::Action(Bolt,Context);
    TestTrue(TEXT("A higher UI layer owning input suppresses sending, not the readiness display"),!View.bCanSubmitIntent&&View.State==TEXT("就绪"));
    Context.bInputCaptured=false;Context.bOwnContext=false;View=LDHUD::Action(Bolt,Context);
    TestTrue(TEXT("A stale match or life context never sends"),!View.bCanSubmitIntent&&(View.ExecutionBlocks&LDHUD::ActionUnsynced));
    return true;
}
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FLDHUDMatchTimerTest,"Lockdown.Rules.HUDMatchTimer",EAutomationTestFlags::EditorContext|EAutomationTestFlags::EngineFilter)
bool FLDHUDMatchTimerTest::RunTest(const FString& Parameters)
{
    FLDPublicMatchView Public;Public.Generation=4;Public.Phase=ELDMatchPhase::Rest;Public.StartedAtMs=50000;
    TestEqualSensitive(TEXT("A clock behind the match start reads 0:00"),LDHUD::MatchTimer(Public,true,46000),FString(TEXT("0:00")));
    TestEqualSensitive(TEXT("The match start (the opening rest) reads 0:00"),LDHUD::MatchTimer(Public,true,50000),FString(TEXT("0:00")));
    Public.Phase=ELDMatchPhase::Development;
    TestEqualSensitive(TEXT("Elapsed seconds round down"),LDHUD::MatchTimer(Public,true,50999),FString(TEXT("0:00")));
    TestEqualSensitive(TEXT("Minutes carry no leading zero"),LDHUD::MatchTimer(Public,true,62000),FString(TEXT("0:12")));
    TestEqualSensitive(TEXT("Seconds keep two digits"),LDHUD::MatchTimer(Public,true,115000),FString(TEXT("1:05")));
    TestEqualSensitive(TEXT("Ten minutes and more show their own digits"),LDHUD::MatchTimer(Public,true,50000+725000),FString(TEXT("12:05")));
    TestTrue(TEXT("Without the authority clock no time is guessed"),LDHUD::MatchTimer(Public,false,62000).IsEmpty());
    Public.StartedAtMs=0;
    TestTrue(TEXT("Without a published match start no time is shown"),LDHUD::MatchTimer(Public,true,62000).IsEmpty());
    return true;
}
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FLDHUDRestTimelineTest,"Lockdown.Rules.HUDRestTimeline",EAutomationTestFlags::EditorContext|EAutomationTestFlags::EngineFilter)
bool FLDHUDRestTimelineTest::RunTest(const FString& Parameters)
{
    // #198: the timeline banner and the rest return countdown come from the public timeline only.
    const FGuid Self=FGuid::NewGuid();
    FLDPublicMatchView Public;Public.Generation=4;Public.Phase=ELDMatchPhase::Rest;
    FLDTimelineView& Timeline=Public.Timeline;
    Timeline.Generation=4;Timeline.Stage=ELDMatchStage::Rest;Timeline.RestIndex=1;Timeline.FieldSegment=1;Timeline.Step=ELDRestStep::Build;
    Timeline.StepStartedAtMs=100000;Timeline.StepEndsAtMs=125000;
    LDHUD::FTimelineView View=LDHUD::TimelineBanner(Public,Self,true,105000);
    TestEqualSensitive(TEXT("A rest names its index, step and whole seconds left"),View.Headline,
        LDTerms::RestLabel(1)+TEXT(" · ")+LDTerms::RestBuild+TEXT(" · 剩 20 秒"));
    TestTrue(TEXT("A rest build step carries no PK sign-up line"),View.Detail.IsEmpty());
    View=LDHUD::TimelineBanner(Public,Self,false,0);
    TestTrue(TEXT("Without the authority clock nothing is guessed"),View.Headline.EndsWith(TEXT("时间同步中")));
    TestTrue(TEXT("No return countdown outside the return step"),LDHUD::RestReturnCountdown(Public,true,110000).IsEmpty());
    Timeline.Step=ELDRestStep::Return;Timeline.StepStartedAtMs=130000;Timeline.StepEndsAtMs=135000;
    View=LDHUD::TimelineBanner(Public,Self,true,131200);
    TestTrue(TEXT("The return step counts down"),View.Headline==LDTerms::RestLabel(1)+TEXT(" · ")+LDTerms::RestReturn+TEXT(" · 剩 4 秒"));
    TestEqualSensitive(TEXT("The return countdown shows whole seconds rounded up"),LDHUD::RestReturnCountdown(Public,true,131200),FString(TEXT("4")));
    TestEqualSensitive(TEXT("The last millisecond still reads 1"),LDHUD::RestReturnCountdown(Public,true,134999),FString(TEXT("1")));
    TestEqualSensitive(TEXT("Reaching the end holds 1 until the authority enters the field"),LDHUD::RestReturnCountdown(Public,true,136000),FString(TEXT("1")));
    TestTrue(TEXT("Without the authority clock no countdown is guessed"),LDHUD::RestReturnCountdown(Public,false,131200).IsEmpty());
    // The field: T runs from the segment start; "开淫！" greets each field segment.
    Public.Phase=ELDMatchPhase::Development;
    Timeline.Stage=ELDMatchStage::Field;Timeline.Step=ELDRestStep::None;Timeline.FieldBaseMs=180000;Timeline.FieldStartedAtMs=200000;Timeline.FieldEndT=360000;
    Timeline.StepStartedAtMs=200000;Timeline.StepEndsAtMs=380000;
    View=LDHUD::TimelineBanner(Public,Self,true,200500);
    TestEqualSensitive(TEXT("A field segment counts down to the next rest in field time"),View.Headline,LDTerms::FieldSegmentLine(2,3,TEXT("3:00")));
    TestTrue(TEXT("The field has no rest detail"),View.Detail.IsEmpty());
    TestEqualSensitive(TEXT("A field segment starts with the go line"),LDHUD::RestReturnCountdown(Public,true,200500),FString(LDTerms::CountdownGo));
    TestTrue(TEXT("The go line leaves after its moment"),LDHUD::RestReturnCountdown(Public,true,200000+LDHUD::CountdownGoShowMs).IsEmpty());
    Public.Phase=ELDMatchPhase::CaptureOpen;Timeline.Stage=ELDMatchStage::FinalField;Timeline.FieldSegment=3;Timeline.FieldBaseMs=540000;Timeline.FieldEndT=-1;
    TestEqualSensitive(TEXT("The final field names the open flagpole"),LDHUD::TimelineBanner(Public,Self,true,250000).Headline,FString(LDTerms::FinalField));
    Public.Showdown.bStarted=true;Public.Showdown.EndsAtMs=440000;
    View=LDHUD::TimelineBanner(Public,Self,true,310000);
    TestTrue(TEXT("The final field names turf rush and its terminal clock without a warning"),
        View.Headline.StartsWith(TEXT("抢地盘 · "))&&View.Detail.IsEmpty());
    View=LDHUD::TimelineBanner(Public,Self,true,430000);
    TestTrue(TEXT("The last ten seconds add no detail line under the clock"),View.Detail.IsEmpty());
    View=LDHUD::TimelineBanner(Public,Self,false,0);
    TestFalse(TEXT("Without an authority clock no countdown detail is shown"),LDHUD::TimelineDetailVisible(Public,View,false));
    View=LDHUD::TimelineBanner(Public,Self,true,310000);
    TestFalse(TEXT("A covering rest service suppresses the detail"),LDHUD::TimelineDetailVisible(Public,View,true));
    Timeline.Stage=ELDMatchStage::Field;
    TestFalse(TEXT("Ordinary field phases keep timeline detail hidden"),LDHUD::TimelineDetailVisible(Public,View,false));
    Timeline.Stage=ELDMatchStage::FinalField;
    Timeline.Generation=3;
    TestTrue(TEXT("Another generation's timeline shows nothing"),LDHUD::TimelineBanner(Public,Self,true,250000).Headline.IsEmpty()
        &&LDHUD::RestReturnCountdown(Public,true,200500).IsEmpty());
    TestEqualSensitive(TEXT("Ready confirmation is short"),
        LDHUD::RestReadyText(ELDRestReadyResult::Accepted),FString());
    for(const ELDRestReadyResult Refused:{ELDRestReadyResult::NotContender,ELDRestReadyResult::StaleMatch,
        ELDRestReadyResult::StaleWindow,ELDRestReadyResult::NotOpen,ELDRestReadyResult::None})
    {
        TestTrue(FString::Printf(TEXT("Ready refusal %d is explicit"),int32(Refused)),
            LDHUD::RestReadyText(Refused).StartsWith(TEXT("准备失败")));
    }
    // An observed contender-kind unit is named by the public roster only.
    FLDLobbyView Lobby;FLDLobbyMember& Member=Lobby.Members.AddDefaulted_GetRef();Member.ContenderId=Self;Member.Name=TEXT("玩家甲");
    TestEqualSensitive(TEXT("A listed contender keeps its roster name"),LDHUD::ObservedContenderName(Lobby,Self),FString(TEXT("玩家甲")));
    TestTrue(TEXT("An unlisted contender is not given a name"),LDHUD::ObservedContenderName(Lobby,FGuid::NewGuid()).IsEmpty());
    return true;
}
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FLDHUDPacingViewTest,"Lockdown.Rules.HUDPacingView",EAutomationTestFlags::EditorContext|EAutomationTestFlags::EngineFilter)
bool FLDHUDPacingViewTest::RunTest(const FString& Parameters)
{
    // P6: the death screen's spawn choice comes from the own owner projection only; every hotspot and
    // affix has a glyph, a name and a hover line.
    FLDOwnerState Own;Own.Life=5;Own.LifePhase=ELDLifePhase::Dead;
    Own.Pacing.SpawnLife=5;Own.Pacing.SpawnCandidates={TEXT("spawn_0"),TEXT("spawn_3")};
    Own.Pacing.SpawnCandidateCm={FVector(0,0,0),FVector(100,0,0)};Own.Pacing.SpawnChoiceEndsAtMs=14000;
    LDHUD::FSpawnChoiceView Choice=LDHUD::SpawnChoice(Own,true,10200);
    TestTrue(TEXT("A dead life with candidates sees its choice and whole seconds left"),Choice.bVisible&&Choice.Count==2
        &&Choice.Chosen==INDEX_NONE&&Choice.Countdown==TEXT("4"));
    Own.Pacing.SpawnChosen=1;
    TestEqual(TEXT("The chosen candidate is lit"),LDHUD::SpawnChoice(Own,true,10200).Chosen,1);
    TestFalse(TEXT("After its window the choice is gone"),LDHUD::SpawnChoice(Own,true,14001).bVisible);
    // FL-08: the settled place stays readable for the rest of the wait, and a missed choice says it took the default.
    TestTrue(TEXT("After its window the chosen place shows as settled"),LDHUD::SpawnChoice(Own,true,14001).bLocked
        &&LDHUD::SpawnChoice(Own,true,14001).Locked==1&&!LDHUD::SpawnChoice(Own,true,14001).bDefaulted
        &&LDHUD::SpawnChoice(Own,true,14001).Title==TEXT("复活点已定"));
    TestEqual(TEXT("The open choice names its whole seconds left"),LDHUD::SpawnChoice(Own,true,10200).Title,FString(TEXT("选复活点 · 4")));
    Own.Pacing.SpawnChosen=INDEX_NONE;
    TestTrue(TEXT("A missed choice is settled on the first candidate and its title says it was given"),LDHUD::SpawnChoice(Own,true,14001).bDefaulted
        &&LDHUD::SpawnChoice(Own,true,14001).Locked==0&&LDHUD::SpawnChoice(Own,true,14001).Title.Contains(TEXT("自动")));
    Own.Pacing.SpawnChosen=1;
    TestTrue(TEXT("Without the authority clock the choice shows without a guessed countdown"),
        LDHUD::SpawnChoice(Own,false,0).bVisible&&LDHUD::SpawnChoice(Own,false,0).Countdown.IsEmpty());
    Own.Pacing.SpawnLife=4;
    TestFalse(TEXT("Another life's candidates never show"),LDHUD::SpawnChoice(Own,true,10200).bVisible);
    Own.Pacing.SpawnLife=5;Own.LifePhase=ELDLifePhase::Alive;
    TestFalse(TEXT("A living body has no spawn choice"),LDHUD::SpawnChoice(Own,true,10200).bVisible);
    // UI-20: with the build page already open the first-match hints do not ask for its key.
    TestTrue(TEXT("The death and rest hints name the build key only while the page is shut"),
        LDTerms::GuideFieldDeath(TEXT("B")).Contains(TEXT("[B]"))&&!LDTerms::GuideFieldDeath(TEXT("B"),true).Contains(TEXT("[B]"))
        &&!LDTerms::GuideFinalDeath(TEXT("B"),true).Contains(TEXT("[B]"))&&!LDTerms::GuideRest(TEXT("B"),true,3).Contains(TEXT("[B]")));
    TestTrue(TEXT("The first rest explains the configured goal and uses the bound key on a closed workshop"),
        LDTerms::GuideRest(TEXT("G"),false,3).Contains(TEXT("3 枚徽章"))&&LDTerms::GuideRest(TEXT("G"),false,3).Contains(TEXT("[G]")));
    // P3-D 首局三幕: each act once in its own beat, only while the lane is free, with the bound keys and the final's win score.
    {
        using EGuideAct=LDFirstMatchGuide::EAct;
        LDFirstMatchGuide::FActState GuideState;GuideState.bLaneFree=true;GuideState.bAlive=true;
        uint8 GuideTold=0;
        TestTrue(TEXT("No act without its beat"),LDFirstMatchGuide::NextAct(GuideState,GuideTold)==EGuideAct::None&&GuideTold==0);
        GuideState.bOpeningPlanning=true;GuideState.bLaneFree=false;
        TestTrue(TEXT("An act waits for a free lane"),LDFirstMatchGuide::NextAct(GuideState,GuideTold)==EGuideAct::None);
        GuideState.bLaneFree=true;
        TestTrue(TEXT("Act 1 shows once after the R0 vote"),LDFirstMatchGuide::NextAct(GuideState,GuideTold)==EGuideAct::PickCard
            &&LDFirstMatchGuide::NextAct(GuideState,GuideTold)==EGuideAct::None);
        GuideState.bOpeningPlanning=false;GuideState.bFirstField=true;GuideState.UnspentPoints=2;GuideState.bInCombat=true;
        TestTrue(TEXT("Act 2 never interrupts a fight"),LDFirstMatchGuide::NextAct(GuideState,GuideTold)==EGuideAct::None);
        GuideState.bInCombat=false;GuideState.bPageOpen=true;
        TestTrue(TEXT("Act 2 waits for the page to close"),LDFirstMatchGuide::NextAct(GuideState,GuideTold)==EGuideAct::None);
        GuideState.bPageOpen=false;GuideState.UnspentPoints=0;
        TestTrue(TEXT("Act 2 needs points to spend"),LDFirstMatchGuide::NextAct(GuideState,GuideTold)==EGuideAct::None);
        GuideState.UnspentPoints=2;
        TestTrue(TEXT("Act 2 shows once out of combat in F1 with points"),LDFirstMatchGuide::NextAct(GuideState,GuideTold)==EGuideAct::Points
            &&LDFirstMatchGuide::NextAct(GuideState,GuideTold)==EGuideAct::None);
        GuideState.bFirstField=false;GuideState.bFinalTurfLocked=true;GuideState.bAlive=false;
        TestTrue(TEXT("Act 3 shows once in the final's opening lock"),LDFirstMatchGuide::NextAct(GuideState,GuideTold)==EGuideAct::FinalTurf
            &&LDFirstMatchGuide::NextAct(GuideState,GuideTold)==EGuideAct::None);
        TestEqual(TEXT("Act 1 names the bound build and slot keys"),LDFirstMatchGuide::PickCardLine(TEXT("G"),TEXT("A"),false),FString(TEXT("[G] 挑牌装 A 槽")));
        TestEqual(TEXT("Act 1 asks for no key while the page is open"),LDFirstMatchGuide::PickCardLine(TEXT("G"),TEXT("A"),true),FString(TEXT("挑牌装 A 槽")));
        TestEqual(TEXT("Act 2 names the bound stat key"),LDFirstMatchGuide::PointsLine(TEXT("V")),FString(TEXT("按住 [V] 秒加点凑门槛")));
        TestEqual(TEXT("Act 3 states the final's win score"),LDFirstMatchGuide::FinalTurfLine(3),FString(TEXT("终局杀人不算分！中心喷满拿章 → 送栈桥交够 3 枚封王")));
        FLDPublicMatchView GuideView;GuideView.Phase=ELDMatchPhase::Rest;GuideView.Timeline.Step=ELDRestStep::Build;GuideView.Timeline.RestIndex=0;
        GuideView.Daily.Candidates.Add(ELDDailyModifier(1));GuideView.Daily.bVoteOpen=true;
        LDFirstMatchGuide::FActState Beats;LDFirstMatchGuide::BeatsOf(GuideView,Beats);
        TestFalse(TEXT("R0 is not act 1's beat while its vote is open"),Beats.bOpeningPlanning);
        GuideView.Daily.bVoteOpen=false;LDFirstMatchGuide::BeatsOf(GuideView,Beats);
        TestTrue(TEXT("R0's build step after its vote is act 1's beat"),Beats.bOpeningPlanning&&!Beats.bFirstField&&!Beats.bFinalTurfLocked);
        GuideView.Timeline.RestIndex=1;LDFirstMatchGuide::BeatsOf(GuideView,Beats);
        TestFalse(TEXT("A later rest is not act 1's beat"),Beats.bOpeningPlanning);
        GuideView.Phase=ELDMatchPhase::Development;GuideView.Timeline.Step=ELDRestStep::None;GuideView.Timeline.FieldSegment=0;
        LDFirstMatchGuide::BeatsOf(GuideView,Beats);
        TestTrue(TEXT("F1 is act 2's beat"),Beats.bFirstField&&!Beats.bOpeningPlanning);
        GuideView.Timeline.FieldSegment=1;LDFirstMatchGuide::BeatsOf(GuideView,Beats);
        TestFalse(TEXT("F2 is not act 2's beat"),Beats.bFirstField);
        GuideView.Phase=ELDMatchPhase::CaptureOpen;GuideView.Timeline.FieldSegment=3;GuideView.Showdown.bStarted=true;GuideView.CircleState=ELDCircleState::NotOpen;
        LDFirstMatchGuide::BeatsOf(GuideView,Beats);
        TestTrue(TEXT("The final's locked opening is act 3's beat"),Beats.bFinalTurfLocked&&!Beats.bFirstField);
        GuideView.CircleState=ELDCircleState::Empty;LDFirstMatchGuide::BeatsOf(GuideView,Beats);
        TestFalse(TEXT("An open turf is past act 3's beat"),Beats.bFinalTurfLocked);
    }
    TestTrue(TEXT("Every refused choice says why in one line"),!LDHUD::SpawnChoiceText(ELDSpawnChoiceResult::NoChoice).IsEmpty()
        &&LDHUD::SpawnChoiceText(ELDSpawnChoiceResult::OutOfRange)!=LDHUD::SpawnChoiceText(ELDSpawnChoiceResult::NoChoice));

    FLDDemoContentParameters Params;
    TSet<FString> Glyphs;
    for(int32 Id=1;Id<=LDPacing::DailyModifiers;++Id)
    {
        const ELDDailyModifier Modifier=ELDDailyModifier(Id);
        if(!LDPacing::DailyLive(Modifier)){continue;}
        TestTrue(FString::Printf(TEXT("Hotspot %d has a name, a one-character glyph and a rule line"),Id),
            FString(LDTerms::DailyName(Modifier)).Len()>0&&FString(LDTerms::DailyGlyph(Modifier)).Len()==1
            &&!LDHUD::DailyDescription(Modifier,Params).IsEmpty());
        Glyphs.Add(LDTerms::DailyGlyph(Modifier));
    }
    TestEqual(TEXT("Every hotspot glyph is distinct"),Glyphs.Num(),LDPacing::DailyLibrary);
    // The rule lines take their numbers from content, distances in metres.
    Params.Daily.SwapIntervalMs=45000;Params.Daily.SwapWarnMs=4000;
    Params.Daily.TyphoonIntervalMs=20000;Params.Daily.TyphoonWarnMs=3000;Params.Daily.TyphoonPushCm.Numerator=400;Params.Daily.TyphoonPushCm.Denominator=1;
    Params.Daily.TyphoonProjectileTurnBp=5000;
    TestEqual(TEXT("The swap line names its period and warning"),LDHUD::DailyDescription(ELDDailyModifier::Swap,Params),
        FString(TEXT("每 45 秒全场两两换位置，换前 4 秒告诉你和谁换")));
    TestEqual(TEXT("The typhoon line gives the push in metres"),LDHUD::DailyDescription(ELDDailyModifier::Typhoon,Params),
        FString(TEXT("每 20 秒顺风刮一阵，人和地面状态吹走 4 米，飞着的弹道往风向偏 50%，提前 3 秒预告")));

    // The vote (APP_SPEC §2.1): public voters per candidate, the own ballot, the leaders, the tally and the countdown.
    {
        FLDLobbyView Lobby;
        const FGuid Me=FGuid::NewGuid(),Other=FGuid::NewGuid(),Bot=FGuid::NewGuid();
        for(const FGuid& Id:{Me,Other,Bot})
        {
            FLDLobbyMember& Member=Lobby.Members.AddDefaulted_GetRef();Member.ContenderId=Id;
            Member.Kind=Id==Bot?ELDContenderKind::OpponentAI:ELDContenderKind::Human;
        }
        FLDDailyView Daily;Daily.Segment=1;Daily.bVoteOpen=true;Daily.VoteClosesAtMs=20000;
        Daily.Candidates={ELDDailyModifier::Ice,ELDDailyModifier::Swap,ELDDailyModifier::Overtime};
        const auto Ballot=[&Daily](const FGuid& Who,uint8 Choice){FLDDailyBallotView& Entry=Daily.Ballots.AddDefaulted_GetRef();Entry.Contender=Who;Entry.Choice=Choice;};
        Ballot(Me,1);Ballot(Other,1);Ballot(Bot,7);
        const LDHUD::FDailyVoteView Vote=LDHUD::DailyVote(Daily,Lobby,Me,true,6000,20000);
        TestTrue(TEXT("Each candidate lists its voters' seats; a ballot outside the candidates is left out"),
            Vote.Candidates.Num()==3&&Vote.Candidates[0].VoterSeats.IsEmpty()&&Vote.Candidates[1].VoterSeats==TArray<int32>({0,1})
            &&Vote.Candidates[2].VoterSeats.IsEmpty());
        TestTrue(TEXT("The own ballot and the leader are marked"),Vote.Mine==1&&Vote.Candidates[1].bMine&&Vote.Candidates[1].bLead
            &&!Vote.Candidates[0].bLead&&!Vote.Candidates[0].bMine);
        TestEqual(TEXT("The tally counts in candidate order"),Vote.Tally,FString(TEXT("0 : 2 : 0")));
        TestTrue(TEXT("The countdown runs to the close as a share of the vote's length"),Vote.Countdown==TEXT("0:14")&&FMath::IsNearlyEqual(Vote.Left,.7f));
        TestEqual(TEXT("The subtitle names the segment the vote decides"),Vote.Subtitle,FString(TEXT("野外 2/3")));
        TestTrue(TEXT("A human contender may vote"),Vote.bCanVote);
        TestTrue(TEXT("Having voted restores Ready's emphasis, but cancelling readiness stays secondary"),
            Vote.ReadyIsPrimary(false,true)&&!Vote.ReadyIsPrimary(true,true));
        TestTrue(TEXT("A card lights its top line when it leads or holds the own ballot"),Vote.Candidates[1].Lit()&&!Vote.Candidates[0].Lit());
        TestFalse(TEXT("Once the own ballot is cast the pick keys go back to the build page"),Vote.KeysVote(true,false));
        TestFalse(TEXT("An AI contender never votes"),LDHUD::DailyVote(Daily,Lobby,Bot,true,6000,20000).bCanVote);
        TestFalse(TEXT("Someone outside the roster only watches"),LDHUD::DailyVote(Daily,Lobby,FGuid::NewGuid(),true,6000,20000).bCanVote);
        TestTrue(TEXT("Without the clock no countdown is guessed"),LDHUD::DailyVote(Daily,Lobby,Me,false,0,20000).Countdown.IsEmpty());
        Daily.Segment=3;
        TestEqual(TEXT("The final's vote says so"),LDHUD::DailyVote(Daily,Lobby,Me,true,6000,20000).Subtitle,FString(TEXT("终局")));
        Daily.Ballots.Reset();
        TestFalse(TEXT("With no ballot nothing leads"),LDHUD::DailyVote(Daily,Lobby,Me,true,6000,20000).Candidates[0].bLead);
        const auto Unvoted=LDHUD::DailyVote(Daily,Lobby,Me,true,6000,20000);
        TestTrue(TEXT("Only a visible unanswered vote takes priority over Ready"),!Unvoted.ReadyIsPrimary(false,true)&&Unvoted.ReadyIsPrimary(false,false));
        TestTrue(TEXT("The pick keys vote while the band shows and this player has no ballot"),Unvoted.KeysVote(true,false));
        TestFalse(TEXT("A hidden band takes no keys"),Unvoted.KeysVote(false,false));
        TestFalse(TEXT("A ballot on its way leaves the keys with the build page"),Unvoted.KeysVote(true,true));
        TestFalse(TEXT("Someone who cannot vote never has the keys taken"),LDHUD::DailyVote(Daily,Lobby,Bot,true,6000,20000).KeysVote(true,false));
        Daily.bVoteOpen=false;
        TestFalse(TEXT("A closed vote takes no ballot"),LDHUD::DailyVote(Daily,Lobby,Me,true,6000,20000).bCanVote);
        TestTrue(TEXT("A vote closing without the local ballot also restores Ready"),LDHUD::DailyVote(Daily,Lobby,Me,true,6000,20000).ReadyIsPrimary(false,false));
        TestTrue(TEXT("Segment labels"),LDHUD::DailySegmentLabel(0)==TEXT("野外 1/3")&&LDHUD::DailySegmentLabel(3)==TEXT("终局"));
        TestTrue(TEXT("Every refused ballot says why in one line"),!LDHUD::DailyVoteText(ELDDailyVoteResult::NotOpen).IsEmpty()
            &&LDHUD::DailyVoteText(ELDDailyVoteResult::NotOpen)!=LDHUD::DailyVoteText(ELDDailyVoteResult::BadChoice));
        // The warnings.
        TestEqual(TEXT("North is world -Y, east +X"),LDHUD::CompassWord(FVector2D(1.,-1.).GetSafeNormal()),FString(TEXT("东北")));
        TestEqual(TEXT("The typhoon warning names the seconds and the way it blows"),LDHUD::TyphoonWarning(FVector2D(0.,1.),2100),FString(TEXT("台风 3 秒后往南刮")));
        TestEqual(TEXT("The swap warning names the partner"),LDHUD::SwapWarning(TEXT("阿梅"),3500),FString(TEXT("4 秒后和 阿梅 换位置")));
        Daily.SwapPairs={Other,Me};
        TestTrue(TEXT("The swap partner comes from the announced pair"),LDHUD::SwapPartner(Daily,Me)==Other&&LDHUD::SwapPartner(Daily,Other)==Me
            &&!LDHUD::SwapPartner(Daily,Bot).IsValid());
    }
    for(int32 Id=1;Id<=LDPacing::CampAffixes;++Id)
    {
        const ELDCampAffix Affix=ELDCampAffix(Id);
        TestTrue(FString::Printf(TEXT("Affix %d has a name, a glyph and a hover line"),Id),
            FString(LDTerms::AffixName(Affix)).Len()>0&&FString(LDTerms::AffixGlyph(Affix)).Len()>0
            &&!LDHUD::AffixDescription(Affix,Params).IsEmpty());
    }
    return true;
}
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FLDHUDCircleColumnsTest,"Lockdown.Rules.HUDCircleColumns",EAutomationTestFlags::EditorContext|EAutomationTestFlags::EngineFilter)
bool FLDHUDCircleColumnsTest::RunTest(const FString& Parameters)
{
    // The top-left phase line around the final turf: one head, never an owner or a guard beside it.
    FLDPublicMatchView Public;Public.Generation=4;Public.Phase=ELDMatchPhase::Development;Public.OpenAtMs=MAX_int64;
    const LDHUD::FCircleView Closed=LDHUD::Circle(Public,true,0);
    TestTrue(TEXT("Before the final field the whole line is the head"),Closed.Head==Closed.Line&&Closed.Owner.IsEmpty()&&Closed.Aside.IsEmpty()&&!Closed.bProgress);
    Public.Showdown.bStarted=true;Public.OpenAtMs=15000;
    const LDHUD::FCircleView Unlock=LDHUD::Circle(Public,true,10000);
    TestEqualSensitive(TEXT("A started final field with the turf still locked counts down to its opening"),Unlock.Line,FString(TEXT("地盘解锁 · "))+LDHUD::TenthsUp(5000));
    TestTrue(TEXT("Without the clock the unlock names no remainder"),LDHUD::Circle(Public,false,0).Line.EndsWith(TEXT("同步中")));
    Public.Phase=ELDMatchPhase::CaptureOpen;Public.CircleState=ELDCircleState::Spraying;
    const LDHUD::FCircleView Open=LDHUD::Circle(Public,true,10000);
    TestTrue(TEXT("The open turf leaves the top-left to the phase line (the strip carries the turf) and never claims a winner"),
        Open.Line==LDHUD::PhaseLine(ELDMatchPhase::CaptureOpen)&&!Open.bProgress&&!Open.Line.Contains(LDTerms::Winner));
    return true;
}
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FLDHUDTurfBarTest,"Lockdown.Rules.HUDTurfBar",EAutomationTestFlags::EditorContext|EAutomationTestFlags::EngineFilter)
bool FLDHUDTurfBarTest::RunTest(const FString& Parameters)
{
    // App Spec §2.2/§7 guidance: one goal at a time, read from the public view alone; the strip, the arrow and the map share it.
    const FGuid Self=FGuid::NewGuid(),Rival=FGuid::NewGuid(),Third=FGuid::NewGuid();
    FLDLobbyView Lobby;
    for(const FGuid& Id:{Self,Rival,Third}){FLDLobbyMember& Member=Lobby.Members.AddDefaulted_GetRef();Member.ContenderId=Id;Member.Name=TEXT("某人");}
    const auto SeatOf=[&Lobby](const FGuid& Id){return LDHUD::SeatOf(Lobby,Id);};
    const auto Scores=[&](int32 Own,int32 Second,int32 Last)
    {
        TArray<FLDTurfScoreView> Rows;
        for(const TPair<FGuid,int32>& Row:{TPair<FGuid,int32>(Self,Own),TPair<FGuid,int32>(Rival,Second),TPair<FGuid,int32>(Third,Last)})
        {FLDTurfScoreView& Score=Rows.AddDefaulted_GetRef();Score.Contender=Row.Key;Score.Score=Row.Value;}
        return Rows;
    };
    FLDPublicMatchView Public;Public.Generation=7;Public.Phase=ELDMatchPhase::CaptureOpen;
    TestFalse(TEXT("No strip before the final field"),LDHUD::TurfBar(Public,Self,SeatOf,true,0).bShown);
    Public.Showdown.bStarted=true;Public.Showdown.SprayMs=8000;Public.Showdown.SprayFloorsMs={3000,6000};Public.Showdown.DeliverMs=2000;
    Public.Showdown.EmblemLifeMs=60000;Public.Showdown.WinScore=2;
    Public.TurfCentreCm=FVector(-659.,1600.,0.);Public.TurfRadiusCm=500.f;
    Public.Scores=Scores(0,1,0);

    // State 1: the turf is open and no emblem is out: spray, own bar with the floor ticks, every contender's spray.
    Public.CircleState=ELDCircleState::Spraying;
    FLDSprayView Own;Own.Contender=Self;Own.Presentation=0;Own.bRunning=true;Own.SinceMs=0;
    FLDSprayView Held;Held.Contender=Rival;Held.Presentation=1;Held.bRunning=false;Held.KeptMs=2000;
    Public.Sprays={Own,Held};
    const LDHUD::FTurfBarView Spray=LDHUD::TurfBar(Public,Self,SeatOf,true,4000);
    TestTrue(TEXT("Open turf, no emblem: the goal is the spray, the arrow points at the turf"),Spray.bShown&&Spray.Goal==LDHUD::ETurfGoal::Spray
        &&Spray.Head==LDTerms::TurfGoalSpray&&Spray.bHasGoal&&Spray.GoalCm.Equals(Public.TurfCentreCm)&&FMath::IsNearlyEqual(Spray.GoalRadiusCm,500.f));
    TestTrue(TEXT("The own spray is the own channel bar with both floors as ticks"),FMath::IsNearlyEqual(Spray.OwnProgress,.5f)&&Spray.bOwnChannel
        &&Spray.Floors.Num()==2&&FMath::IsNearlyEqual(Spray.Floors[0],.375f)&&FMath::IsNearlyEqual(Spray.Floors[1],.75f)&&!Spray.bOwnFrozen);
    {
        FLDPublicMatchView Frozen=Public;Frozen.Sprays[0].bRunning=false;Frozen.Sprays[0].KeptMs=3000;
        const LDHUD::FTurfBarView FrozenBar=LDHUD::TurfBar(Frozen,Self,SeatOf,true,4000);
        TestTrue(TEXT("A frozen own spray names the cause on the same goal and keeps progress"),FrozenBar.bOwnFrozen
            &&FrozenBar.Head.Contains(TEXT("画地"))&&FMath::IsNearlyEqual(FrozenBar.OwnProgress,.375f));
    }
    if(TestEqual(TEXT("Every contender has a seat on the strip in roster order"),Spray.Seats.Num(),3))
    {
        TestTrue(TEXT("A running spray shows under its avatar"),Spray.Seats[0].bSelf&&Spray.Seats[0].Seat==0&&FMath::IsNearlyEqual(Spray.Seats[0].Spray,.5f)&&Spray.Seats[0].bSprayRunning);
        TestTrue(TEXT("A spray frozen by a zone shows its kept progress, not running, beside his score"),Spray.Seats[1].Seat==1&&Spray.Seats[1].Score==1
            &&FMath::IsNearlyEqual(Spray.Seats[1].Spray,.25f)&&!Spray.Seats[1].bSprayRunning);
        TestTrue(TEXT("A contender outside the turf shows no spray"),Spray.Seats[2].Spray<0.f&&!Spray.Seats[2].bSprayRunning);
    }
    TestTrue(TEXT("No emblem means no life countdown"),Spray.LifeLeft<0.f&&Spray.Countdown.IsEmpty()&&!Spray.bCarrying);
    {
        // Phase 4 A2: every contender with a delivered emblem gets the spine's seat-ink ◆, carrying or not, in roster order.
        TestTrue(TEXT("One delivered emblem marks its seat on the spine without a carrier"),Spray.PointMarkSeats==TArray<int32>{1}&&Spray.MatchPointSeats.IsEmpty());
        FLDPublicMatchView Marks=Public;Marks.Scores=Scores(1,0,2);
        TestTrue(TEXT("Every scorer is marked, nobody at zero"),LDHUD::TurfBar(Marks,Self,SeatOf,true,4000).PointMarkSeats==(TArray<int32>{0,2}));
        Marks.Scores=Scores(0,0,0);
        TestTrue(TEXT("Nobody has delivered: no marks"),LDHUD::TurfBar(Marks,Self,SeatOf,true,4000).PointMarkSeats.IsEmpty());
    }
    {
        const LDHUD::FTurfBarView Blind=LDHUD::TurfBar(Public,Self,SeatOf,false,4000);
        TestTrue(TEXT("Without the clock a running spray is not guessed; a frozen one is still known"),Blind.OwnProgress<0.f&&!Blind.bOwnChannel
            &&Blind.Seats[0].Spray<0.f&&FMath::IsNearlyEqual(Blind.Seats[1].Spray,.25f));
    }

    // The turf shut: locked at the opening, or closed until it reopens after the emblem left.
    {
        FLDPublicMatchView Locked=Public;Locked.Phase=ELDMatchPhase::Development;Locked.CircleState=ELDCircleState::NotOpen;Locked.Sprays.Reset();Locked.OpenAtMs=9000;
        const LDHUD::FTurfBarView Wait=LDHUD::TurfBar(Locked,Self,SeatOf,true,4000);
        TestTrue(TEXT("The final's opening shows the strip waiting on the turf with its countdown"),Wait.bShown&&Wait.Goal==LDHUD::ETurfGoal::Wait
            &&Wait.Head==LDTerms::TurfGoalWait&&Wait.Countdown==LDHUD::Clock(5000)&&Wait.bHasGoal&&Wait.OwnProgress<0.f&&Wait.Floors.IsEmpty());
        FLDPublicMatchView Shut=Public;Shut.CircleState=ELDCircleState::Closed;Shut.Sprays.Reset();Shut.ReopenAtMs=7000;
        TestTrue(TEXT("A closed turf counts down to its reopening"),LDHUD::TurfBar(Shut,Self,SeatOf,true,4000).Countdown==LDHUD::Clock(3000));
        Shut.ReopenAtMs=0;
        TestTrue(TEXT("A reopening not yet scheduled prints no countdown"),LDHUD::TurfBar(Shut,Self,SeatOf,true,4000).Countdown.IsEmpty());
    }

    // State 2: someone else carries: intercept him; his public marker is the goal, the emblem's life counts down.
    Public.CircleState=ELDCircleState::Closed;Public.Sprays.Reset();
    FLDEmblemView& Emblem=Public.Emblems.AddDefaulted_GetRef();Emblem.Serial=1;Emblem.Carrier=Rival;Emblem.PositionCm=FVector(100.,200.,0.);Emblem.ExpireAtMs=34000;
    const LDHUD::FTurfBarView Chase=LDHUD::TurfBar(Public,Self,SeatOf,true,4000);
    TestTrue(TEXT("Another carrier: intercept him at his marker"),Chase.Goal==LDHUD::ETurfGoal::Intercept&&Chase.Head==LDTerms::TurfGoalIntercept
        &&Chase.CarrierSeat==1&&Chase.Seats[1].bCarrier&&Chase.bHasGoal&&Chase.GoalCm.Equals(FVector(100.,200.,0.)));
    TestTrue(TEXT("The emblem's life from its mint counts down"),FMath::IsNearlyEqual(Chase.LifeLeft,.5f)&&Chase.Countdown==TEXT("0:30"));
    TestTrue(TEXT("A carrier one delivery from the win is the match point"),Chase.MatchPointSeats==TArray<int32>{1}&&Chase.Seats[1].bMatchPoint
        &&LDHUD::MatchPointCarriers(Public)==TArray<FGuid>{Rival});

    // State 3: the player carries: deliver at the one gate, with the distance to its edge, then the delivery bar inside it.
    FLDDeliveryGateView& Gate=Public.Gates.AddDefaulted_GetRef();Gate.CentreCm=FVector(-9750.,1500.,0.);Gate.RadiusCm=300.f;
    FLDPublicMatchView Carrying=Public;Carrying.Emblems[0].Carrier=Self;
    const FVector Feet(0.,1500.,90.);
    const LDHUD::FTurfBarView Run=LDHUD::TurfBar(Carrying,Self,SeatOf,true,4000,&Feet);
    TestTrue(TEXT("Carrying: deliver to the gate, the arrow points at it"),Run.Goal==LDHUD::ETurfGoal::Deliver&&Run.Head==LDTerms::TurfGoalDeliver
        &&Run.bCarrying&&!Run.bDelivering&&Run.GoalCm.Equals(Gate.CentreCm)&&FMath::IsNearlyEqual(Run.GoalRadiusCm,300.f));
    TestEqualSensitive(TEXT("The remaining way is metres to the gate's edge, rounded up"),Run.Distance,FString(TEXT("95 米")));
    TestTrue(TEXT("Carrying is no match point at zero and keeps the life countdown"),Run.MatchPointSeats.IsEmpty()&&Run.Countdown==TEXT("0:30")&&Run.OwnProgress<0.f);
    TestTrue(TEXT("Without the own feet no distance is guessed"),LDHUD::TurfBar(Carrying,Self,SeatOf,true,4000).Distance.IsEmpty());
    Carrying.Emblems[0].DeliverDueAtMs=5000;
    const LDHUD::FTurfBarView In=LDHUD::TurfBar(Carrying,Self,SeatOf,true,4000,&Feet);
    TestTrue(TEXT("Inside the gate the delivery is the own channel bar"),In.bDelivering&&In.bOwnChannel&&FMath::IsNearlyEqual(In.OwnProgress,.5f)&&In.Distance.IsEmpty());
    Carrying.Emblems[0].DeliverDueAtMs=0;Carrying.Emblems[0].bDeliverHeld=true;Carrying.Emblems[0].DeliverKeptMs=1000;
    const auto HeldRead=LDHUD::TurfBar(Carrying,Self,SeatOf,true,4000,&Feet);
    TestTrue(TEXT("A held carrier keeps the half-read channel"),HeldRead.bOwnChannel&&HeldRead.bOwnFrozen&&FMath::IsNearlyEqual(HeldRead.OwnProgress,.5f));
    {
        using EHint=LDHUD::EStageHint;
        LDHUD::FStageHints Hints;
        FLDPublicMatchView Field;
        Field.Phase=ELDMatchPhase::Development;
        Field.Objectives.SetNum(1);
        Field.Objectives[0].Kind=ELDObjectiveKind::MiniFlag;Field.Objectives[0].Phase=ELDObjectivePhase::Announced;
        Field.Objectives[0].Serial=1;Field.Objectives[0].RadiusCm=200.f;Field.Objectives[0].ClosesAtT=100000;
        TestTrue(TEXT("An announcement is not yet a playable flag"),Hints.Observe(Field,Self,4000,true)==EHint::None);
        Field.Objectives[0].Phase=ELDObjectivePhase::Open;
        LDHUD::FStageHints Missed;
        TestTrue(TEXT("Priority feedback defers the flag only within its opening"),
            Hints.Observe(Field,Self,4000,false)==EHint::None&&Hints.Observe(Field,Self,4100,true)==EHint::Flag
            &&Hints.Observe(Field,Self,4200,true)==EHint::None&&Missed.Observe(Field,Self,4100,false)==EHint::None);
        Field.Objectives[0].Phase=ELDObjectivePhase::Expired;
        TestTrue(TEXT("No catch-up after close"),Missed.Observe(Field,Self,4300,true)==EHint::None);
        Field.Objectives[0].Phase=ELDObjectivePhase::Open;Field.Objectives[0].Serial=3;
        TestTrue(TEXT("F3 is not a replay of F1"),Missed.Observe(Field,Self,4400,true)==EHint::None);
        FLDPublicMatchView Area=Public;Area.Emblems.Reset();Area.CircleState=ELDCircleState::NotOpen;
        TestTrue(TEXT("Locked turf is not yet a spray"),Hints.Observe(Area,Self,4000,true)==EHint::None);
        Area.CircleState=ELDCircleState::Spraying;
        TestTrue(TEXT("Spraying is taught once and both sides learn what blocks the first delivery"),
            Hints.Observe(Area,Self,4000,true)==EHint::Turf&&Hints.Observe(Area,Self,4100,true)==EHint::None
            &&Hints.Observe(Public,Self,4200,true)==EHint::Gate&&!Hints.bCarrier
            &&Hints.Observe(Carrying,Self,4300,true)==EHint::None&&Hints.bCarrier);
        LDHUD::FStageHints CarrierHints;
        TestTrue(TEXT("A held delivery yields to the pause and is taught only while still carrying"),
            CarrierHints.Observe(Carrying,Self,4200,false)==EHint::None&&CarrierHints.Observe(Carrying,Self,4400,true)==EHint::Gate
            &&CarrierHints.Observe(Carrying,Self,4500,true)==EHint::None);
        LDHUD::FStageHints Lost;
        FLDPublicMatchView Dropped=Carrying;Dropped.Emblems[0].Carrier.Invalidate();
        TestTrue(TEXT("A lost emblem cannot leave a deferred tip"),
            Lost.Observe(Carrying,Self,4200,false)==EHint::None&&Lost.Observe(Dropped,Self,4300,true)==EHint::None
            &&Lost.Observe(Carrying,Self,4400,true)==EHint::None);
        TestTrue(TEXT("The active target switches between turf, rival emblem and gate"),
            FString(LDHUD::TurfGlyph(Spray.Goal))==LDTerms::TurfGlyph&&FString(LDHUD::TurfGlyph(Chase.Goal))==LDTerms::EmblemGlyph
            &&FString(LDHUD::TurfGlyph(HeldRead.Goal))==LDTerms::GateGlyph);
    }
    {
        FLDOwnerState Defender;Defender.Match=Public.Generation;Defender.ContenderId=Self;Defender.Life=1;Defender.LifePhase=ELDLifePhase::Alive;
        LDHUD::FTurfDefense Defense;
        const FVector Edge=Gate.CentreCm+FVector(Gate.RadiusCm,0.,500.);
        const auto Note=[&](const FVector* At){return FString(Defense.Observe(Public,Defender,At,4000));};
        Emblem.bDeliverHeld=true;
        Defender.ProtectedUntilMs=4001;
        TestTrue(TEXT("Protected defenders do not claim a hold"),Note(&Edge).IsEmpty());
        Defender.ProtectedUntilMs=4000;
        TestTrue(TEXT("No pawn or outside the gate gives no hold"),Note(nullptr).IsEmpty()&&Note(&Feet).IsEmpty());
        TestTrue(TEXT("A hold at zero progress includes the XY boundary"),Note(&Edge)==LDTerms::TurfInterceptHeld);
        TestTrue(TEXT("Leaving while another defender holds is not a resume"),Note(&Feet).IsEmpty());
        Emblem.bDeliverHeld=false;Emblem.DeliverDueAtMs=5500;
        TestTrue(TEXT("The observed read resumes after leaving"),Note(&Feet)==LDTerms::TurfInterceptResumed);
        Emblem.DeliverDueAtMs=0;
        TestTrue(TEXT("An interrupted read clears the notice"),Note(&Feet).IsEmpty());
        Emblem.DeliverDueAtMs=5500;
        TestTrue(TEXT("A fresh read after a break is not a resume"),Note(&Edge).IsEmpty());
        Emblem.DeliverDueAtMs=0;Emblem.bDeliverHeld=true;Note(&Edge);
        ++Defender.Life;Emblem.bDeliverHeld=false;Emblem.DeliverDueAtMs=5500;
        TestTrue(TEXT("A new life does not inherit the hold"),Note(&Feet).IsEmpty());
        Emblem.DeliverDueAtMs=0;
    }

    // State 4: the emblem lies on the ground: pick it up where it fell.
    FLDPublicMatchView Ground=Public;Ground.Emblems[0].Carrier.Invalidate();Ground.Emblems[0].PositionCm=FVector(300.,0.,0.);
    const LDHUD::FTurfBarView Pick=LDHUD::TurfBar(Ground,Self,SeatOf,true,4000);
    TestTrue(TEXT("On the ground: pick it up at the drop point, life still running"),Pick.Goal==LDHUD::ETurfGoal::Pickup&&Pick.Head==LDTerms::TurfGoalPickup
        &&Pick.GoalCm.Equals(FVector(300.,0.,0.))&&FMath::IsNearlyEqual(Pick.LifeLeft,.5f)&&Pick.CarrierSeat==INDEX_NONE);
    TestTrue(TEXT("One delivery from the win without the emblem in hand is no match point"),LDHUD::MatchPointCarriers(Ground).IsEmpty());

    // The feed tells mint, drop, pickup, the match point, the delivery and an expiry as plate and glyph lines.
    LDHUD::FEventFeed Feed;
    LDHUD::FEventFeedInput Input;Input.Lobby=&Lobby;Input.Self=Self;Input.LocalSeconds=1.;
    FLDPublicMatchView Before=Public;Before.Emblems.Reset();
    Input.Public=&Before;Feed.Observe(Input);
    FLDPublicMatchView Minted=Before;
    {FLDEmblemView& Mint=Minted.Emblems.AddDefaulted_GetRef();Mint.Serial=5;Mint.Carrier=Self;Mint.ExpireAtMs=64000;}
    Input.Public=&Minted;Input.LocalSeconds=2.;Feed.Observe(Input);
    const LDHUD::FEventLine* MintLine=Feed.Lines().FindByPredicate([](const LDHUD::FEventLine& Line){return Line.Emblem==LDHUD::FEventLine::EEmblem::Minted;});
    TestTrue(TEXT("A mint names the sprayer's seat and says so in words"),MintLine&&MintLine->EmblemSeat==0&&MintLine->bSelf&&MintLine->Text==LDTerms::EmblemMinted(TEXT("你")));
    FLDPublicMatchView Fallen=Minted;Fallen.Emblems[0].Carrier.Invalidate();
    Input.Public=&Fallen;Input.LocalSeconds=3.;Feed.Observe(Input);
    TestTrue(TEXT("A drop names the seat that dropped it"),Feed.Lines().ContainsByPredicate([](const LDHUD::FEventLine& Line)
        {return Line.Emblem==LDHUD::FEventLine::EEmblem::Dropped&&Line.EmblemSeat==0;}));
    FLDPublicMatchView Picked=Fallen;Picked.Emblems[0].Carrier=Rival;
    Input.Public=&Picked;Input.LocalSeconds=4.;Feed.Observe(Input);
    TestTrue(TEXT("A pickup names the picker's seat"),Feed.Lines().ContainsByPredicate([](const LDHUD::FEventLine& Line)
        {return Line.Emblem==LDHUD::FEventLine::EEmblem::Picked&&Line.EmblemSeat==1&&!Line.bSelf;}));
    const TArray<LDHUD::FEventLine> Points=Feed.Lines().FilterByPredicate([](const LDHUD::FEventLine& Line){return Line.Text.StartsWith(TEXT("赛点"));});
    TestTrue(TEXT("A rival one delivery from the win taking the emblem calls the match point once, naming the gate's way"),
        Points.Num()==1&&Points[0].Text==LDTerms::MatchPoint(TEXT("某人 2"))&&!Points[0].bSelf&&Points[0].bWarning);
    FLDPublicMatchView Delivered=Picked;Delivered.Emblems.Reset();Delivered.Scores=Scores(0,2,0);
    Input.Public=&Delivered;Input.LocalSeconds=5.;Feed.Observe(Input);
    const LDHUD::FEventLine* Scored=Feed.Lines().FindByPredicate([](const LDHUD::FEventLine& Line){return Line.Emblem==LDHUD::FEventLine::EEmblem::Delivered;});
    TestTrue(TEXT("A delivery carries the score against the win"),Scored&&Scored->EmblemSeat==1&&Scored->EmblemScore==2&&Scored->EmblemWin==2);
    TestFalse(TEXT("A delivered emblem is not told as expired"),Feed.Lines().ContainsByPredicate([](const LDHUD::FEventLine& Line){return Line.Text==LDTerms::EmblemExpired;}));
    FLDPublicMatchView Again=Delivered;
    {FLDEmblemView& Mint=Again.Emblems.AddDefaulted_GetRef();Mint.Serial=6;Mint.Carrier=Third;Mint.ExpireAtMs=70000;}
    Input.Public=&Again;Input.LocalSeconds=6.;Feed.Observe(Input);
    FLDPublicMatchView Gone=Again;Gone.Emblems.Reset();
    Input.Public=&Gone;Input.LocalSeconds=7.;Feed.Observe(Input);
    TestTrue(TEXT("An emblem gone without a delivery is told as expired"),!Feed.Lines().IsEmpty()&&Feed.Lines().Last().Text==LDTerms::EmblemExpired);
    Input.LocalSeconds=20.;Feed.Observe(Input);
    const auto History=Feed.RecentEmblems(Gone.Generation);
    TestTrue(TEXT("The review keeps the latest observed emblem changes after the feed fades, not inferred deliveries"),
        Feed.Lines().IsEmpty()&&History.Num()==4&&History[0].Emblem==LDHUD::FEventLine::EEmblem::Dropped
        &&History[2].EmblemScore==2&&History[3].Emblem==LDHUD::FEventLine::EEmblem::Minted);
    TestTrue(TEXT("No previous match events in a new result"),Feed.RecentEmblems(Gone.Generation+1).IsEmpty());

    // FL-02 and review on #467: a stolen route is told as lost (which one, or the whole commission), never as expired, and a
    // commission no camp could be found for says so.
    {
        FLDCommissionView Commission;Commission.Segment=1;Commission.Phase=ELDCommissionPhase::Open;Commission.EliteRewardXP=300;Commission.MidRewardXP=200;
        for(const TCHAR* Camp:{TEXT("camp_elite"),TEXT("camp_mid_a"),TEXT("camp_mid_b")})
        {FLDCommissionCampView& Row=Commission.Camps.AddDefaulted_GetRef();Row.CampId=Camp;Row.bElite=Row.CampId==FName(TEXT("camp_elite"));}
        Input.OwnCommission=&Commission;Input.LocalSeconds=8.;Feed.Observe(Input);
        TestTrue(TEXT("A new commission is given with both routes"),Feed.AssistPrompts().Contains(LDTerms::CommissionGiven(300,200)));
        Commission.Camps[0].bVoid=true;Commission.Camps[0].VoidedBy=Rival;
        Input.LocalSeconds=9.;Feed.Observe(Input);
        TestTrue(TEXT("A stolen elite camp names the elite route, its clearer, and leaves the other"),
            Feed.AssistPrompts().Contains(LDTerms::CommissionLost(true,false,TEXT("某人 2"))));
        Commission.Camps[1].bVoid=Commission.Camps[2].bVoid=true;Commission.Camps[1].VoidedBy=Commission.Camps[2].VoidedBy=Third;
        Commission.Phase=ELDCommissionPhase::Expired;
        Input.LocalSeconds=10.;Feed.Observe(Input);
        TestTrue(TEXT("The second stolen route ends the commission as lost to its own clearer, not expired"),
            Feed.AssistPrompts().Contains(LDTerms::CommissionLost(true,true,TEXT("某人 3")))&&!Feed.AssistPrompts().Contains(LDTerms::CommissionExpired()));
        FLDCommissionView Empty;Empty.Segment=2;Empty.Phase=ELDCommissionPhase::Expired;
        Input.OwnCommission=&Empty;Input.LocalSeconds=11.;Feed.Observe(Input);
        TestTrue(TEXT("A segment with no commission camp says so once"),Feed.AssistPrompts().Num()==1&&Feed.AssistPrompts()[0]==LDTerms::CommissionNone());
        Input.LocalSeconds=12.;Feed.Observe(Input);
        TestTrue(TEXT("and not again"),Feed.AssistPrompts().IsEmpty());
        // FL-01: the tracker offers a choice only while two routes are live.
        FLDCommissionView Track;Track.Segment=3;Track.Phase=ELDCommissionPhase::Open;Track.EliteRewardXP=300;Track.MidRewardXP=200;
        for(const TCHAR* Camp:{TEXT("camp_elite"),TEXT("camp_mid_a"),TEXT("camp_mid_b")})
        {FLDCommissionCampView& Row=Track.Camps.AddDefaulted_GetRef();Row.CampId=Camp;Row.bElite=Row.CampId==FName(TEXT("camp_elite"));}
        const LDHUD::FCommissionStrip Both=LDHUD::CommissionStrip(Track,146000);
        TestEqualSensitive(TEXT("The strip's time reads m:ss"),Both.Clock,FString(TEXT("2:26")));
        TestEqualSensitive(TEXT("The strip shows each camp kind and no reward"),Both.Progress,
            FString::Printf(TEXT("%s 0/1 · %s 任 2 选 1"),LDTerms::CampElite,LDTerms::CampHigh));
        TestTrue(TEXT("Live camps race: the first clear ends it; the rewards are in the tooltip"),Both.Tip.Contains(TEXT("（先清先结）"))&&Both.Tip.Contains(TEXT("+300"))&&Both.Tip.Contains(TEXT("+200")));
        Track.Camps[0].bVoid=true;
        const LDHUD::FCommissionStrip One=LDHUD::CommissionStrip(Track,146000);
        TestTrue(TEXT("One void route leaves no race to offer"),!One.Tip.Contains(TEXT("（先清先结）"))&&One.Progress.Contains(TEXT("作废")));
        Track.Phase=ELDCommissionPhase::Expired;
        TestFalse(TEXT("A closed commission shows no strip"),LDHUD::CommissionStrip(Track,146000).IsShown());
        Input.OwnCommission=nullptr;
    }
    return true;
}
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FLDHUDPublicMatchTest,"Lockdown.Rules.HUDPublicMatch",EAutomationTestFlags::EditorContext|EAutomationTestFlags::EngineFilter)
bool FLDHUDPublicMatchTest::RunTest(const FString& Parameters)
{
    // #198: the flagpole opens when the final field begins; until then its opening instant is unscheduled (MAX_int64).
    FLDPublicMatchView Public;Public.Generation=4;Public.Phase=ELDMatchPhase::Development;Public.OpenAtMs=MAX_int64;
    const FString Closed=LDTerms::Development;
    TestEqualSensitive(TEXT("Development names the phase and prints no countdown"),LDHUD::Circle(Public,true,500).Line,Closed);
    TestEqualSensitive(TEXT("A running countdown never reads 0:00 before the opening"),LDHUD::Clock(1),FString(TEXT("0:01")));
    TestEqualSensitive(TEXT("Without the authority clock the line is the same"),LDHUD::Circle(Public,false,0).Line,Closed);
    Public.Phase=ELDMatchPhase::CaptureOpen;Public.CircleState=ELDCircleState::Spraying;
    TestEqualSensitive(TEXT("The open turf's line names the phase"),LDHUD::Circle(Public,true,0).Line,FString(LDTerms::CaptureOpened));
    FLDKillNotice Notice;Notice.Cause=ELDKillCause::Contender;
    TestEqualSensitive(TEXT("A contender kill names both public roster names"),LDHUD::KillLine(Notice,TEXT("乙"),TEXT("甲"),LDTerms::CampLow,LDTerms::CampHigh,LDTerms::CampElite,LDTerms::Boss),LDTerms::KillLine(TEXT("甲"),TEXT("乙")));
    Notice.Cause=ELDKillCause::CampHigh;
    TestEqualSensitive(TEXT("A camp death names the tier creature, not a hidden attacker"),LDHUD::KillLine(Notice,TEXT("乙"),TEXT("甲"),LDTerms::CampLow,LDTerms::CampHigh,LDTerms::CampElite,LDTerms::Boss),LDTerms::KilledByLine(TEXT("乙"),LDTerms::CampHigh));
    Notice.Cause=ELDKillCause::Unowned;
    TestEqualSensitive(TEXT("A death without a contender owner says so"),LDHUD::KillLine(Notice,TEXT("乙"),FString(),LDTerms::CampLow,LDTerms::CampHigh,LDTerms::CampElite,LDTerms::Boss),FString(TEXT("乙 "))+LDTerms::Dead+TEXT("（无参赛者击杀）"));
    Notice.Cause=ELDKillCause::Boss;
    TestEqualSensitive(TEXT("A Boss death names the 画饼老板"),LDHUD::KillLine(Notice,TEXT("乙"),TEXT("甲"),LDTerms::CampLow,LDTerms::CampHigh,LDTerms::CampElite,LDTerms::Boss),
        LDTerms::KilledByLine(TEXT("乙"),LDTerms::Boss));
    FLDResultView Result;Result.Reason=ELDMatchEndReason::ScoreReached;Result.Winner=FGuid::NewGuid();
    TestEqualSensitive(TEXT("A score win crowns the one winner"),LDHUD::ResultHeadline(Result,TEXT("甲")),LDTerms::Crowned(TEXT("甲")));
    TestTrue(TEXT("The crowning names the winner and says no more than the result"),LDTerms::Crowned(TEXT("甲")).StartsWith(TEXT("甲 "))&&!LDTerms::Crowned(TEXT("甲")).Contains(TEXT("恭喜")));
    Result.Reason=ELDMatchEndReason::NoChampion;Result.Winner.Invalidate();
    TestEqualSensitive(TEXT("A tied turf rush says there is no single winner"),LDHUD::ResultHeadline(Result,FString()),FString(TEXT("抢地盘结束 · 没有唯一的胜者")));
    Result.Reason=ELDMatchEndReason::HostEnded;
    TestEqualSensitive(TEXT("A Host-ended match has no winner"),LDHUD::ResultHeadline(Result,FString()),FString(TEXT("房主结束了本局 · "))+LDTerms::NoCapture);
    FLDResultRow Row;Row.ContenderId=FGuid::NewGuid();Row.Name=TEXT("机器人");Row.Kind=ELDContenderKind::OpponentAI;Row.bLeft=true;Row.Kills=3;Row.Deaths=1;Row.FinalLevel=7;
    const LDHUD::FResultRowView Shown=LDHUD::ResultRow(Row,Row.ContenderId,FGuid());
    TestTrue(TEXT("A frozen row keeps the departed AI and its statistics"),Shown.Name==TEXT("机器人（AI）（已离开）")&&Shown.Kills==TEXT("3")&&Shown.Deaths==TEXT("1")&&Shown.Level==TEXT("7")&&Shown.bWinner);
    TestFalse(TEXT("Statistics never mark a winner on their own"),LDHUD::ResultRow(Row,FGuid(),FGuid()).bWinner);
    const FGuid Me=FGuid::NewGuid();
    // D26: the event feed names the Boss's last hit.
    FLDBossView Dean;
    Dean.Phase=ELDBossPhase::Down;Dean.KilledBy=Me;Dean.DownAtMs=90000;
    // FL-06 A2: the own last hit reads its XP (the Boss row) and stat bonus (REWARD.BossStatPoints) from content.
    FLDDemoContentDefinitions BossRewards;BossRewards.Boss.Id=TEXT("monster_dean");BossRewards.Parameters.BossStatPoints=2;
    BossRewards.Parameters.BountyPoints=3;BossRewards.Parameters.BountyMaxPoints=5;BossRewards.Parameters.BountyAssistPoints=2;BossRewards.Parameters.LeaderSurvivalPointMs=90000;
    {FLDDemoMonsterDefinition& BossRow=BossRewards.Monsters.AddDefaulted_GetRef();BossRow.Id=TEXT("monster_dean");BossRow.Tier=ELDDemoCampTier::Boss;BossRow.RewardXP=650;}
    TestEqualSensitive(TEXT("The last hit is told its XP and attribute points"),LDHUD::BossDownLine(Dean,Me,FString(),LDTerms::Boss,&BossRewards),
        FString(TEXT("你放倒了 "))+LDTerms::Boss+TEXT(" · +650 流量，+2 属性点"));
    TestEqualSensitive(TEXT("Without content the numbers are left out, never guessed"),LDHUD::BossDownLine(Dean,Me,FString(),LDTerms::Boss),
        FString(TEXT("你放倒了 "))+LDTerms::Boss);
    TestFalse(TEXT("No 吃到大饼 buff is promised any more"),LDHUD::BossDownLine(Dean,Me,FString(),LDTerms::Boss,&BossRewards).Contains(TEXT("吃到大饼")));
    TestEqualSensitive(TEXT("The Boss's appearance names the last hit's points and its orbs"),LDTerms::BossAppeared(LDTerms::Boss,2),
        FString(LDTerms::Boss)+TEXT(" 出场了 · 最后一击 +2 属性点，倒地还爆属性回血球"));
    TestEqualSensitive(TEXT("Others see the public roster name"),LDHUD::BossDownLine(Dean,FGuid::NewGuid(),TEXT("甲"),LDTerms::Boss),
        LDTerms::BossDownBy(TEXT("甲"),LDTerms::Boss));
    // D27: the 上热搜 line names the leader (#144: no bounty); the leader is told directly.
    FLDLeaderView Named;
    TestTrue(TEXT("Nobody named shows no leader line"),LDHUD::LeaderLine(Named.Leader,Me,FString()).IsEmpty());
    Named.Leader=FGuid::NewGuid();Named.RefreshedAtMs=20000;
    TestEqualSensitive(TEXT("Another contender's notice names the public roster name, his bounty floor and the assist share"),LDHUD::LeaderLine(Named.Leader,Me,TEXT("甲"),&BossRewards),
        FString(TEXT("上热搜：甲 · 悬赏 +3 属性点，临死前助攻各 +2")));
    TestEqualSensitive(TEXT("Phase 2D: a saved pool past the floor raises the bounty, capped at its top"),LDHUD::LeaderLine(Named.Leader,Me,TEXT("甲"),&BossRewards,9),
        FString(TEXT("上热搜：甲 · 悬赏 +5 属性点，临死前助攻各 +2")));
    TestTrue(TEXT("The notice is called 上热搜 and carries no gold"),LDHUD::LeaderLine(Named.Leader,Me,TEXT("甲")).StartsWith(LDTerms::Leader)
        &&!LDHUD::LeaderLine(Named.Leader,Me,TEXT("甲"),&BossRewards).Contains(TEXT("赏金")));
    TestEqualSensitive(TEXT("An unlisted leader is not given an invented name"),LDHUD::LeaderLine(Named.Leader,Me,FString()),LDTerms::LeaderNamed(TEXT("未列名参赛者"),0));
    Named.Leader=Me;
    TestEqualSensitive(TEXT("The leader is told its rough place is public, how often surviving pays and that its killer takes the bounty"),
        LDHUD::LeaderLine(Named.Leader,Me,TEXT("我"),&BossRewards),FString(TEXT("你上热搜了 · 大概位置公开，活着每 90 秒 悬赏 +1；谁放倒你谁拿走悬赏 +3 属性点")));
    return true;
}
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FLDHUDCardTextTest,"Lockdown.Rules.HUDCardText",EAutomationTestFlags::EditorContext|EAutomationTestFlags::EngineFilter)
bool FLDHUDCardTextTest::RunTest(const FString& Parameters)
{
    // #147/#198 card templates: every number reads a typed field of the active's single value set grown for the owner's level.
    FLDDemoEffectDefinition Stun;Stun.Opcode=uint8(ELDDemoEffectOp::Stun);Stun.DurationMs=1000;
    FLDDemoEffectDefinition Damage;Damage.Opcode=uint8(ELDDemoEffectOp::Damage);Damage.BaseP2=6000;Damage.ADRatioBp=5000;
    FLDDemoEffectDefinition Slow;Slow.Opcode=uint8(ELDDemoEffectOp::Slow);Slow.RatioBp=2500;Slow.DurationMs=1500;
    FLDDemoAbilityValues Values;Values.MomentumCostP2=5000;Values.CooldownMs=10000;Values.Effects={Stun,Damage,Slow};
    LDHUD::FCardStats L1;L1.ADP2=7000;
    const LDHUD::FCardText Face=LDHUD::CardText(TEXT("眩晕目标 [stun.duration] 秒，造成 [damage.amount] 伤害。"),Values,L1,1000);
    TestEqualSensitive(TEXT("Level 1 numbers: base plus the coefficient times the owner's AD"),Face.Plain,FString(TEXT("眩晕目标 1 秒，造成 95 伤害。")));
    TestEqualSensitive(TEXT("Keywords are bold"),Face.Rich,FString(TEXT("<b>眩晕</>目标 1 秒，造成 95 伤害。")));
    TestTrue(TEXT("The keywords used are listed in glossary order"),Face.bComplete&&Face.Keywords==TArray<FString>{TEXT("眩晕")});
    TestTrue(TEXT("and the card lists each placeholder's value"),Face.Values==TArray<FString>({TEXT("1"),TEXT("95")}));
    LDHUD::FCardStats L5=L1;L5.Level=5;
    TestEqualSensitive(TEXT("Level 5 grows the base (60 x 1.4 + 35) but not the duration"),
        LDHUD::CardText(TEXT("眩晕目标 [stun.duration] 秒，造成 [damage.amount] 伤害。"),Values,L5,1000).Plain,FString(TEXT("眩晕目标 1 秒，造成 119 伤害。")));
    LDHUD::FCardStats BlueprintStats=L5;BlueprintStats.bShowScalingFormula=true;
    const LDHUD::FCardText BlueprintFace=LDHUD::CardText(
        TEXT("眩晕目标 [stun.duration] 秒，造成 [damage.amount] 伤害。"),Values,BlueprintStats,1000);
    TestTrue(TEXT("A blueprint renders fixed values and attribute scaling without assuming the recorded player's attributes"),
        BlueprintFace.bComplete&&BlueprintFace.Plain==TEXT("眩晕目标 1 秒，造成 84 + 50%攻击力 伤害。"));
    FLDDemoEffectDefinition Shield;Shield.Opcode=uint8(ELDDemoEffectOp::Shield);Shield.BaseP2=2500;
    Shield.ArmorRatioBp=3500;Shield.SecondaryRatioBp=2000;
    FLDDemoAbilityValues ShieldValues;ShieldValues.Effects.Add(Shield);
    BlueprintStats.Level=1;
    TestEqualSensitive(TEXT("A blueprint burst keeps the resistance coefficient and multiplier"),
        LDHUD::CardText(TEXT("造成 [shield.burst] 伤害。"),ShieldValues,BlueprintStats,1000).Plain,
        FString(TEXT("造成 (25 + 35%抗性) × 20% 伤害。")));
    LDHUD::FCardStats L12=L1;L12.Level=12;
    TestEqualSensitive(TEXT("One growth step through every level (60 x 2.1 + 35)"),
        LDHUD::CardText(TEXT("造成 [damage.amount] 伤害。"),Values,L12,1000).Plain,FString(TEXT("造成 161 伤害。")));
    TestFalse(TEXT("An active's template never reads a per-point bonus"),
        LDHUD::CardText(TEXT("每点 +[per_point.ADFlat]。"),Values,L1,1000).bComplete);
    // Max-HP coefficients: damage reads only the bonus max HP; a shield reads the whole maximum.
    FLDDemoEffectDefinition HPDamage;HPDamage.Opcode=uint8(ELDDemoEffectOp::Damage);HPDamage.BaseP2=6000;HPDamage.MaxHPRatioBp=300;
    FLDDemoEffectDefinition HPShield;HPShield.Opcode=uint8(ELDDemoEffectOp::Shield);HPShield.BaseP2=2500;HPShield.MaxHPRatioBp=600;
    HPShield.DurationMs=3000;
    FLDDemoAbilityValues HPValues;HPValues.Effects={HPDamage,HPShield};
    LDHUD::FCardStats Bulky=L1;Bulky.MaxHPP2=300000;Bulky.BonusMaxHPP2=100000;
    TestEqualSensitive(TEXT("3000 max HP with 1000 bonus: damage 60 + 3% x 1000, shield 25 + 6% x 3000"),
        LDHUD::CardText(TEXT("造成 [damage.amount] 伤害，获得 [shield.amount] 护盾。"),HPValues,Bulky,1000).Plain,
        FString(TEXT("造成 90 伤害，获得 205 护盾。")));
    LDHUD::FCardStats Lean=L1;Lean.MaxHPP2=86000;
    TestEqualSensitive(TEXT("Without bonus max HP the damage is its base alone and the shields still read the maximum"),
        LDHUD::CardText(TEXT("造成 [damage.amount] 伤害，获得 [shield.amount] 护盾。"),HPValues,Lean,1000).Plain,
        FString(TEXT("造成 60 伤害，获得 77 护盾。")));
    LDHUD::FCardStats HPBlueprint=L1;HPBlueprint.bShowScalingFormula=true;
    TestEqualSensitive(TEXT("A blueprint names which maximum each coefficient reads"),
        LDHUD::CardText(TEXT("造成 [damage.amount] 伤害，获得 [shield.amount] 护盾。"),HPValues,HPBlueprint,1000).Plain,
        FString(TEXT("造成 60 + 3%自身额外生命上限 伤害，获得 25 + 6%自身生命上限 护盾。")));
    // #198 stat rows: [per_point.<Stat>] reads the per-point bonus exactly as authored, decimals kept and never grown.
    FLDDemoStatDefinition Brains;Brains.Id=TEXT("hud_rules_fixture_brains");
    FLDDemoStatBonus AP;AP.Stat=ELDDemoBonusStat::APFlat;AP.Amount=500;
    FLDDemoStatBonus Haste;Haste.Stat=ELDDemoBonusStat::CooldownHasteFlat;Haste.Amount=100;
    FLDDemoStatBonus Regen;Regen.Stat=ELDDemoBonusStat::MomentumRegenFlat;Regen.Cm.Numerator=6;Regen.Cm.Denominator=100;
    FLDDemoStatBonus Crit;Crit.Stat=ELDDemoBonusStat::CritChanceBonusRatio;Crit.Amount=40;
    Brains.PerPoint={AP,Haste,Regen,Crit};
    const FString StatTemplate=TEXT("每点技能强度 +[per_point.APFlat]、技能急速 +[per_point.CooldownHasteFlat]、交战时劲回复 +[per_point.MomentumRegenFlat]/秒、暴击率 +[per_point.CritChanceBonusRatio]%。");
    const LDHUD::FCardText StatFace=LDHUD::StatCardText(StatTemplate,Brains);
    TestEqualSensitive(TEXT("A stat row shows its per-point bonuses; momentum regeneration reads its Cm fraction"),StatFace.Plain,
        FString(TEXT("每点技能强度 +5、技能急速 +1、交战时劲回复 +0.06/秒、暴击率 +0.4%。")));
    TestTrue(TEXT("Every per-point placeholder reads a number"),StatFace.bComplete&&StatFace.Values.Num()==4);
    TestFalse(TEXT("A stat's template never reads an active's effect"),LDHUD::StatCardText(TEXT("造成 [damage.amount] 伤害。"),Brains).bComplete);
    TestFalse(TEXT("A per-point bonus the stat lacks is never shown as a number"),LDHUD::StatCardText(TEXT("+[per_point.ResistFlat]"),Brains).bComplete);
    const LDHUD::FCardText Both=LDHUD::CardText(TEXT("被减速或被控制的敌人。"),Values,L1,1000);
    TestTrue(TEXT("Slow and control are separate keywords"),Both.Keywords==TArray<FString>({TEXT("减速"),TEXT("控制")})
        &&Both.Rich==TEXT("被<b>减速</>或被<b>控制</>的敌人。"));
    const LDHUD::FCardText Absent=LDHUD::CardText(TEXT("获得 [shield.amount] 护盾。"),Values,L1,1000);
    TestTrue(TEXT("A placeholder of an absent effect is never shown as a number"),!Absent.bComplete&&Absent.Plain.Contains(TEXT("?")));
    TestFalse(TEXT("A broken template is refused"),LDHUD::CardText(TEXT("造成 [damage] 伤害。"),Values,L1,1000).bComplete);
    TArray<LDDemoCardText::FToken> Tokens;FString Error;
    TestFalse(TEXT("An unknown op is refused"),LDDemoCardText::Parse(TEXT("[teleport.amount]"),Tokens,Error));
    TestFalse(TEXT("A stray bracket is refused"),LDDemoCardText::Parse(TEXT("造成 ] 伤害"),Tokens,Error));
    FLDBlueprintRecord BlueprintRecord;
    BlueprintRecord.FinalBuild.Cards.Add({TEXT("card_double_dash"),TEXT("dash"),FString(),FString()});
    BlueprintRecord.FinalBuild.Cards.Add({TEXT("card_live_wire"),TEXT("body"),FString(),TEXT("fire")});
    const FString BlueprintHistory=ULDBlueprintPanel::Describe(BlueprintRecord,nullptr);
    TestTrue(TEXT("Blueprint card places read as columns and elements, never raw target keys"),
        BlueprintHistory.Contains(TEXT("card_double_dash → 冲刺（D）"))
        &&BlueprintHistory.Contains(FString(TEXT("card_live_wire → "))+LDTerms::ColumnBody+TEXT(" · ")+LDHUD::ElementName(ELDDemoElement::Fire))
        &&!BlueprintHistory.Contains(TEXT("body ·")));
    {
        // The blueprint page names the current endings and no developer metadata.
        FLDBlueprintRecord Ended=BlueprintRecord;
        Ended.EndReason=TEXT("score_reached");Ended.Outcome=TEXT("won");Ended.ProductVersion=TEXT("0.0.0-test");Ended.FinalRevision=777;
        const FString Won=ULDBlueprintPanel::Describe(Ended,nullptr);
        Ended.EndReason=TEXT("score_timeout");Ended.Outcome=TEXT("lost");
        const FString Timed=ULDBlueprintPanel::Describe(Ended,nullptr);
        Ended.EndReason=TEXT("no_champion");Ended.Outcome=TEXT("none");
        const FString Nobody=ULDBlueprintPanel::Describe(Ended,nullptr);
        TestTrue(TEXT("Blueprint outcomes name the winner without inferring an unrecorded delivery"),
            Won.Contains(LDTerms::Winner)&&!Won.Contains(TEXT("交够徽章"))&&Timed.Contains(TEXT("到时判胜"))
            &&Nobody.Contains(TEXT("无人获胜")));
        TestTrue(TEXT("Blueprint text hides protocol, catalog and revision metadata"),!Won.Contains(TEXT("0.0.0-test"))&&!Won.Contains(TEXT("777"))
            &&!Won.Contains(TEXT("协议"))&&!Won.Contains(TEXT("修订")));
    }
    {
        // 怎么玩 names the keys the player has bound, never the literal defaults.
        LDTerms::FHowToKeys Keys;
        Keys.Move=TEXT("鼠标左键");Keys.Q=TEXT("1");Keys.W=TEXT("2");Keys.E=TEXT("3");Keys.Build=TEXT("F1");Keys.Stats=TEXT("F2");
        FString Cards;
        for(int32 Index=0;Index<LDTerms::HowToCards;++Index){Cards+=LDTerms::HowToTitle(Index)+LDTerms::HowToBody(Index,Keys);}
        TestTrue(TEXT("How-to cards use the bound keys"),Cards.Contains(TEXT("鼠标左键"))&&Cards.Contains(TEXT("1/2/3"))
            &&Cards.Contains(TEXT("F1"))&&Cards.Contains(TEXT("F2")));
        TestFalse(TEXT("How-to cards name no default key"),Cards.Contains(TEXT("右键"))||Cards.Contains(TEXT("Q/W/E"))
            ||Cards.Contains(TEXT(" B "))||Cards.Contains(TEXT(" C ")));
    }
    TestTrue(TEXT("Keyword lines explain each keyword in bold"),LDHUD::KeywordLines({TEXT("定身")}).Num()==1
        &&LDHUD::KeywordLines({TEXT("定身")})[0].StartsWith(TEXT("<b>定身</>：")));
    for(const TCHAR* Reaction:{LDTerms::ReactionFog,LDTerms::ReactionConduct,LDTerms::ReactionOverload})
    {
        const LDHUD::FCardText Text=LDHUD::CardText(Reaction,{},L1,1000);
        const TArray<FString> Lines=LDHUD::KeywordLines(Text.Keywords);
        TestTrue(FString(Reaction)+TEXT(" in a card brings its explanation"),Lines.Num()==1&&Lines[0].Contains(LDTerms::ReactionExplanation(Reaction)));
    }
    for(const LDTerms::FCardKeyword& Keyword:LDTerms::CardKeywords)
    {
        const FString Explain=Keyword.Explain;
        TestFalse(FString(Keyword.Name)+TEXT(" never mentions spray or guard"),Explain.Contains(TEXT("喷漆"))||Explain.Contains(TEXT("守护")));
    }
    return true;
}
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FLDHUDContentParametersTest,"Lockdown.Rules.HUDContentParameters",EAutomationTestFlags::EditorContext|EAutomationTestFlags::EngineFilter)
bool FLDHUDContentParametersTest::RunTest(const FString& Parameters)
{
    FLDDemoStatBonus Stat;Stat.Stat=ELDDemoBonusStat::ADFlat;Stat.Amount=2000;
    TestEqualSensitive(TEXT("Flat stats are P2 points"),LDHUD::StatLine(Stat),FString(LDTerms::AttackDamage)+TEXT(" +20"));
    Stat.Stat=ELDDemoBonusStat::AttackSpeedBonusRatio;Stat.Amount=1000;
    TestEqualSensitive(TEXT("Ratio stats are basis points"),LDHUD::StatLine(Stat),FString(LDTerms::AttackSpeed)+TEXT(" +10%"));
    Stat.Stat=ELDDemoBonusStat::AttackRangeCmFlat;Stat.Amount=0;Stat.Cm.Numerator=40;Stat.Cm.Denominator=1;
    TestEqualSensitive(TEXT("Range bonuses read in metres"),LDHUD::StatLine(Stat),FString(TEXT("攻击距离 +0.4 米")));
    FLDDemoEffectDefinition Damage;Damage.Opcode=uint8(ELDDemoEffectOp::Damage);Damage.BaseP2=10000;Damage.ADRatioBp=8000;Damage.APRatioBp=6500;
    TestEqualSensitive(TEXT("Damage uses the approved term and its AD and AP scaling"),LDHUD::EffectLine(Damage),FString::Printf(TEXT("%s 100 + 80%%%s + 65%%%s"),LDTerms::Damage,LDTerms::AttackDamage,LDTerms::AbilityPower));
    FLDDemoEffectDefinition Daze;Daze.Opcode=uint8(ELDDemoEffectOp::Stun);Daze.DurationMs=1300;
    TestEqualSensitive(TEXT("Control duration is shown in seconds"),LDHUD::EffectLine(Daze),FString(LDTerms::Stun)+TEXT(" 1.3 秒"));
    FLDDemoEffectDefinition Unknown;Unknown.Opcode=200;
    TestTrue(TEXT("An op with no line of its own shows no id or placeholder"),LDHUD::EffectLine(Unknown).IsEmpty());
    const TArray<LDHUD::FCardRun> Runs=LDHUD::CardRuns(TEXT("留下一片冰面，摆件被打破时减速。"));
    TestTrue(TEXT("A card sentence splits into plain runs and inked terms, the longest word first"),Runs.Num()==7
        &&Runs[0].Text==TEXT("留下一片")&&!Runs[0].bTerm
        &&Runs[1].Text==TEXT("冰面")&&Runs[1].Ink==LDHUD::ECardInk::Chill&&Runs[1].bKeyword
        &&Runs[3].Text==TEXT("摆件")&&Runs[3].Ink==LDHUD::ECardInk::Thing&&!Runs[3].bKeyword
        &&Runs[5].Text==TEXT("减速")&&Runs[5].Ink==LDHUD::ECardInk::Control&&Runs[5].bKeyword
        &&Runs[6].Text==TEXT("。"));
    const TArray<LDHUD::FCardRun> Scaled=LDHUD::CardRuns(TEXT("伤害随你的生命上限。"));
    TestTrue(TEXT("Both what a card does and what it reads of yours are inked"),Scaled.Num()==4
        &&Scaled[0].Ink==LDHUD::ECardInk::Damage&&Scaled[2].Text==TEXT("生命上限")&&Scaled[2].Ink==LDHUD::ECardInk::Stat);
    FLDDemoAbilityValues Cost;Cost.MomentumCostP2=4500;Cost.CooldownMs=6400;Cost.Effects.Add(Damage);
    TestEqualSensitive(TEXT("An active's cost line carries momentum and cooldown"),LDHUD::CostLine(Cost),FString(LDTerms::Momentum)+TEXT(" 45 · 冷却 6.4 秒"));
    FLDDemoContentDefinitions Content;FLDDemoAbilityDefinition Bolt;Bolt.Id=TEXT("hud_rules_fixture_bolt");
    Bolt.Target.Mode=ELDDemoTargetMode::DirectionProjectile;Bolt.Target.RangeCm.Numerator=650;Bolt.Target.RangeCm.Denominator=1;
    Bolt.Values=Cost;Content.Abilities.Add(Bolt);
    Content.Parameters.SkillGrowthPerLevelBp=1000;
    LDHUD::FCardStats Stats;
    AddExpectedMessage(TEXT("LD_HUD_DISPLAY_TEXT_MISSING hud_rules_fixture_bolt"),ELogVerbosity::Error,EAutomationExpectedMessageFlags::Contains,0,false);
    const LDHUD::FActiveCardView Missing=LDHUD::ActiveCard(TEXT("hud_rules_fixture_bolt"),&Content,Stats);
    TestTrue(TEXT("An active without its display row says so instead of inventing a face"),
        !Missing.bKnown&&Missing.SentencePlain==TEXT("内容目录中找不到该技能"));
    AddExpectedMessage(TEXT("LD_HUD_DISPLAY_TEXT_MISSING hud_rules_fixture_unknown"),ELogVerbosity::Error,EAutomationExpectedMessageFlags::Contains,0,false);
    TestTrue(TEXT("An active the catalog lacks says so too"),!LDHUD::ActiveCard(TEXT("hud_rules_fixture_unknown"),&Content,Stats).bKnown);
    FLDDemoDisplayDefinition BoltDisplay;BoltDisplay.Id=TEXT("hud_rules_fixture_bolt");BoltDisplay.IconId=TEXT("icon_hud_rules_fixture_bolt");
    BoltDisplay.NameText=TEXT("测试飞弹");BoltDisplay.DescriptionText=TEXT("命中造成 [damage.amount] 伤害并减速。");
    Content.Display.Add(BoltDisplay);
    const LDHUD::FActiveCardView Card=LDHUD::ActiveCard(TEXT("hud_rules_fixture_bolt"),&Content,Stats);
    TestTrue(TEXT("The card face is the sentence with this level's numbers and its keywords"),Card.bKnown
        &&Card.SentencePlain==TEXT("命中造成 100 伤害并减速。")&&Card.Sentence==TEXT("命中造成 100 伤害并<b>减速</>。")
        &&Card.Keywords.Num()==1&&Card.Keywords[0].StartsWith(TEXT("<b>减速</>：")));
    TestTrue(TEXT("The card shows the target form and the cost"),Card.Target==TEXT("方向弹道 · 射程 6.5 米")&&Card.Cost==LDHUD::CostLine(Cost));
    TestTrue(TEXT("An active card draws its display icon, with the name's first character only as the missing-icon stand-in"),
        Card.Glyph==Card.Name.Left(1)&&Card.IconId==TEXT("icon_hud_rules_fixture_bolt"));
    LDHUD::FCardStats L4;L4.Level=4;
    TestTrue(TEXT("A higher owner level grows the number on the same card (one skill level, #198)"),
        LDHUD::ActiveCard(TEXT("hud_rules_fixture_bolt"),&Content,L4).SentencePlain==TEXT("命中造成 130 伤害并减速。"));
    // #198 stat rows: name, per-point text and the allocated points; a stat without its display row says so.
    FLDDemoStatDefinition Skin;Skin.Id=TEXT("hud_rules_fixture_skin");
    FLDDemoStatBonus Resist;Resist.Stat=ELDDemoBonusStat::ResistFlat;Resist.Amount=250;
    Skin.PerPoint={Resist};
    AddExpectedMessage(TEXT("LD_HUD_DISPLAY_TEXT_MISSING hud_rules_fixture_skin"),ELogVerbosity::Error,EAutomationExpectedMessageFlags::Contains,0,false);
    const LDHUD::FStatRowView NoRow=LDHUD::StatRow(Skin,2,&Content);
    TestTrue(TEXT("A stat without its display row says so"),!NoRow.bKnown&&NoRow.Points==2&&NoRow.PerPoint==TEXT("内容目录中找不到该属性"));
    FLDDemoDisplayDefinition SkinDisplay;SkinDisplay.Id=Skin.Id;SkinDisplay.IconId=TEXT("icon_hud_rules_fixture_skin");
    SkinDisplay.DescriptionText=TEXT("每点抗性 +[per_point.ResistFlat]。");
    Content.Display.Add(SkinDisplay);
    const LDHUD::FStatRowView SkinRow=LDHUD::StatRow(Skin,3,&Content);
    TestTrue(TEXT("A stat row shows its per-point text, its icon and the allocated points"),SkinRow.bKnown&&SkinRow.Points==3
        &&SkinRow.PerPoint==TEXT("每点抗性 +2.5。")&&SkinRow.IconId==TEXT("icon_hud_rules_fixture_skin")&&SkinRow.StatId==FName(*Skin.Id));
    {
        // The stat icon's popup: each raised attribute's current value and the gain of one point; a missing row reads "?".
        FLDCombatAttributeRowView ResistRow;ResistRow.Attribute=uint8(ELDProjectedAttribute::Resist);ResistRow.Final.Numerator=105;ResistRow.Final.Denominator=2;
        FLDDemoStatDefinition Strong;Strong.Id=TEXT("hud_rules_fixture_strong");
        FLDDemoStatBonus Crit;Crit.Stat=ELDDemoBonusStat::CritChanceBonusRatio;Crit.Amount=40;
        FLDDemoStatBonus Regen;Regen.Stat=ELDDemoBonusStat::HPRegenFlat;Regen.Cm.Numerator=2;Regen.Cm.Denominator=25;
        Strong.PerPoint={Resist,Crit,Regen};
        const TArray<LDHUD::FStatEffectView> Effects=LDHUD::StatEffects(Strong,{ResistRow});
        TestTrue(TEXT("A stat's popup lists each raised attribute with its current value and per-point gain"),Effects.Num()==3
            &&Effects[0].Attribute==LDTerms::Resist&&Effects[0].Current==TEXT("52.5")&&Effects[0].PerPoint==TEXT("+2.5")
            &&Effects[1].Attribute==LDTerms::CritChance()&&Effects[1].Current==TEXT("?")&&Effects[1].PerPoint==TEXT("+0.4%")
            &&Effects[2].Attribute==LDTerms::HealthRegen()&&Effects[2].PerPoint==TEXT("+0.08/秒"));
    }
    FLDCombatAttributeRowView Crit;Crit.Attribute=uint8(ELDProjectedAttribute::CritChance);Crit.Final.Numerator=1;Crit.Final.Denominator=5;Crit.Base.Denominator=1;
    Crit.Level.Denominator=1;Crit.Choices.Numerator=1;Crit.Choices.Denominator=50;
    const LDHUD::FAttributeRowView Row=LDHUD::AttributeRow(Crit);
    TestTrue(TEXT("Attribute rows use the approved name and show ratios as percent"),Row.Name==LDTerms::CritChance()&&Row.Final==TEXT("20%"));
    TestTrue(TEXT("The breakdown names the allocated points' term, never a card or an opening"),Row.Breakdown.Contains(TEXT("属性点 2%"))
        &&!Row.Breakdown.Contains(TEXT("卡"))&&!Row.Breakdown.Contains(TEXT("开局")));
    TestEqualSensitive(TEXT("A dead owner's growth refusal names the state, not a trade"),LDHUD::GrowthReasonText(ELDGrowthReason::Dead),FString(LDTerms::Dead));
    TestEqualSensitive(TEXT("Combat rejections are explained"),LDHUD::CombatRejectText(ELDCombatReject::OutOfRange),FString(TEXT("超出射程")));
    FLDCombatEntryView Entry;Entry.DefinitionId=NAME_None;Entry.Unavailable=ELDCombatReject::SourceUnavailable;
    const LDHUD::FActionInput Empty=LDHUD::ActionInput(Entry,LDHUD::EActionSlot::Q,&Content);
    TestTrue(TEXT("An empty combat entry is an explicit empty source with the server reason kept for display"),Empty.bProjected&&!Empty.bHasSource&&Empty.ServerBlock==TEXT("没有可用来源"));
    TestTrue(TEXT("An empty slot has no icon"),Empty.IconId.IsEmpty()&&LDHUD::Action(Empty,LDHUD::FActionContext()).IconId.IsEmpty());
    FLDCombatEntryView BoltEntry;BoltEntry.DefinitionId=TEXT("hud_rules_fixture_bolt");
    const LDHUD::FActionInput BoltInput=LDHUD::ActionInput(BoltEntry,LDHUD::EActionSlot::Q,&Content);
    TestTrue(TEXT("A bound slot draws its definition's display icon"),BoltInput.IconId==TEXT("icon_hud_rules_fixture_bolt")
        &&LDHUD::Action(BoltInput,LDHUD::FActionContext()).IconId==TEXT("icon_hud_rules_fixture_bolt"));
    FLDCombatEntryView DashEntry;DashEntry.DefinitionId=TEXT("dash");
    TestEqualSensitive(TEXT("The dash has its own icon without a display row"),LDHUD::ActionInput(DashEntry,LDHUD::EActionSlot::Dash,&Content).IconId,
        FString(LDUIIcons::Dash));
    return true;
}
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FLDHUDStatWheelTest,"Lockdown.Rules.HUDStatWheel",EAutomationTestFlags::EditorContext|EAutomationTestFlags::EngineFilter)
bool FLDHUDStatWheelTest::RunTest(const FString& Parameters)
{
    // The wheel targets the stat under the event. The ring stages its own points until release, while the build page
    // and band keep their direct allocation and rest refund behavior.
    TSharedPtr<const FLDDemoContentSnapshot> Catalog;
    if(!LDTestApprovedFixture::Read(*this,Catalog)){return false;}
    const FLDDemoContentDefinitions& Content=Catalog->Get();
    LDTestApprovedDisplay::FScopedTable Table;if(!Table.RegisterApproved(*this,Content)){return false;}
    const FLDAttributeProjectionResult Base=LDAttributeProjection::Project(FLDAttributeBuildValues(1,{}),*Catalog);
    if(!TestTrue(TEXT("The bare level-1 build projects"),Base.IsSuccess())){return false;}
    LDHUD::FCardStats L1;L1.ADP2=Base.Value->Final.ADP2;L1.APP2=Base.Value->Final.APP2;L1.MaxHPP2=Base.Value->Final.MaxHPP2;L1.ResistP2=Base.Value->Final.ResistP2;
    UWorld* World=UWorld::CreateWorld(EWorldType::Game,false);
    if(!TestNotNull(TEXT("The wheel fixture has a world"),World)){return false;}
    ON_SCOPE_EXIT{World->DestroyWorld(false);};
    ULDWorkshop* Workshop=NewObject<ULDWorkshop>(World);Workshop->Initialize();
    ULDStatBar* Bar=NewObject<ULDStatBar>(World);Bar->Initialize();
    UWidgetTree* Tree=NewObject<UWidgetTree>();
    auto* Root=Tree->ConstructWidget<UOverlay>();Tree->RootWidget=Root;
    for(UWidget* Child:{static_cast<UWidget*>(Bar),static_cast<UWidget*>(Workshop)})
    {auto* Slot=Root->AddChildToOverlay(Child);Slot->SetHorizontalAlignment(HAlign_Fill);Slot->SetVerticalAlignment(VAlign_Fill);}
    const TSharedRef<SWidget> Slate=Root->TakeWidget();
    FLDProgressionView View;View.bValid=true;View.Generation=1;View.Life=1;View.Level=4;View.BuildRevision=3;View.UnspentPoints=3;
    for(const FLDDemoStatDefinition* Stat:Content.StatsInDesignOrder()){View.StatPoints.Add({FName(*Stat->Id),2});}
    TArray<FLDBuildCommand> Sent;
    bool bAccept=false;
    Bar->SubmitBuild=[&](const FLDBuildCommand& Command,ELDGrowthReason& Reason)
    {Sent.Add(Command);Reason=bAccept?ELDGrowthReason::None:ELDGrowthReason::InvalidRequest;return uint64(bAccept?1:0);};
    Bar->PeekRequestId=[](){return uint64(1);};
    Workshop->StatBar=Bar;
    ULDWorkshop::FInput Input;Input.Mode=ULDWorkshop::EMode::Open;Input.bShown=true;Input.Progression=&View;Input.Match=1;Input.Content=&Content;
    Input.RestIndex=1;Input.Stage=LDProgression::EMatchStage::Rest;Input.Stats=L1;
    // Laid out far off any desktop, so the real cursor is never over a part and only the wheel events aim.
    const FVector2D Origin(-1000000.,-1000000.);
    const FGeometry Geometry=FGeometry::MakeRoot(FVector2D(1920,1080),FSlateLayoutTransform(1.f,Origin));
    const auto Frame=[&]()
    {
        Bar->Present(&View,1,View.Life,Input.Stage,ELDLifePhase::Alive,&Content,{},true);
        Workshop->Present(Input);
        Slate->SlatePrepass(1.f);
        FHittestGrid HitTest;FSlateWindowElementList Draw{TSharedPtr<SWindow>()};
        Slate->Paint(FPaintArgs(nullptr,HitTest,FVector2D::ZeroVector,1.,1.f/60.f),Geometry,FSlateRect(Origin.X,Origin.Y,Origin.X+1920,Origin.Y+1080),Draw,0,FWidgetStyle(),true);
        for(UUserWidget* Widget:{static_cast<UUserWidget*>(Workshop),static_cast<UUserWidget*>(Bar)})
        {Widget->TakeWidget()->Tick(Widget->GetCachedGeometry(),0.,1.f/60.f);}
    };
    const auto CentreOf=[](const UWidget* Widget){const FGeometry& G=Widget->GetCachedGeometry();return G.GetAbsolutePosition()+G.GetAbsoluteSize()*.5f;};
    const auto Chip=[&](int32 Index)
    {
        for(const auto& Each:Workshop->Layout.Boxes)
        {
            if(Each.Hit.Kind==ULDWorkshop::EHit::Stat&&Each.Hit.Index==Index){return FVector2D(Workshop->GetCachedGeometry().LocalToAbsolute(Each.Box.GetCenter()));}
        }
        return FVector2D(-1.,-1.);
    };
    const auto Wheel=[&](UUserWidget* Target,FVector2D At,float Delta)
    {
        const FPointerEvent Event(0,0,At,At,TSet<FKey>(),EKeys::MouseWheelAxis,Delta,FModifierKeysState());
        Target->TakeWidget()->OnMouseWheel(Target->GetCachedGeometry(),Event);
    };
    const auto Only=[](const FLDBuildCommand& Command,ELDBuildCommandKind Kind,int32 Index)
    {
        if(Command.Kind!=Kind){return false;}
        for(int32 Stat=0;Stat<Command.PointCounts.Num();++Stat){if(Command.PointCounts[Stat]!=(Stat==Index?1:0)){return false;}}
        return Command.PointCounts.IsValidIndex(Index);
    };
    for(int32 Tick=0;Tick<10;++Tick){Frame();}
    if(!TestTrue(TEXT("The page shows its stat rows and the band its cells"),Workshop->View().Stats.Num()>=3&&Bar->CellBox(0)&&Chip(1).X>Origin.X)){return false;}
    // Page rows: up over row 1 allocates stat 1, down over row 2 refunds stat 2.
    const FVector2D Row1=Chip(1),Row2=Chip(2);
    Wheel(Workshop,Row1,1.f);
    TestTrue(TEXT("Wheel up over a page stat row allocates that stat"),Sent.Num()==1&&Only(Sent.Last(),ELDBuildCommandKind::AllocatePoints,1));
    Wheel(Workshop,Row2,-1.f);
    TestTrue(TEXT("Wheel down over a page stat row refunds that stat"),Sent.Num()==2&&Only(Sent.Last(),ELDBuildCommandKind::Respec,2));
    // The closed page (its stat rows folded) ignores a wheel over its previous rows.
    Input.Mode=ULDWorkshop::EMode::Closed;
    for(int32 Tick=0;Tick<5;++Tick){Frame();}
    Wheel(Workshop,Row1,1.f);Wheel(Workshop,Row2,-1.f);
    TestEqual(TEXT("A closed page sends nothing"),Sent.Num(),2);
    Input.Stage=LDProgression::EMatchStage::Live;
    bAccept=true;
    Workshop->PinRing(true,FVector2D(720.,480.));
    Frame();
    const float Mid=(Workshop->Layout.RingInner+Workshop->Layout.RingOuter)*.5f;
    const FVector2D Wedge1=Workshop->GetCachedGeometry().LocalToAbsolute(LDRingPaint::Polar(Workshop->Layout.RingCentre,Mid,72.f));
    const FVector2D Wedge2=Workshop->GetCachedGeometry().LocalToAbsolute(LDRingPaint::Polar(Workshop->Layout.RingCentre,Mid,144.f));
    Wheel(Workshop,Wedge1,1.f);
    Wheel(Workshop,Wedge1,1.f);
    Workshop->ProbeClick(ULDWorkshop::EHit::Stat,INDEX_NONE,2,false);
    Bar->FlushNow();
    TestTrue(TEXT("Clicks and wheel-up preview points without sending a command"),Sent.Num()==2
        &&Workshop->View().Unspent==0&&Workshop->View().Stats[1].Points==4&&Workshop->View().Stats[2].Points==3);
    Wheel(Workshop,Wedge1,-1.f);
    Wheel(Workshop,Wedge2,-1.f);Wheel(Workshop,Wedge2,-1.f);
    TestTrue(TEXT("Wheel down only returns the staged points of the hovered stat"),Sent.Num()==2
        &&Workshop->View().Unspent==2&&Workshop->View().Stats[1].Points==3&&Workshop->View().Stats[2].Points==2);
    // A right click takes one point back: the staged one first; with none staged it is a refund, which the field refuses.
    Workshop->ProbeClick(ULDWorkshop::EHit::Stat,INDEX_NONE,1,true);
    TestTrue(TEXT("A right click on a wedge returns one staged point"),Sent.Num()==2
        &&Workshop->View().Unspent==3&&Workshop->View().Stats[1].Points==2);
    Workshop->ProbeClick(ULDWorkshop::EHit::Stat,INDEX_NONE,2,true);
    Workshop->ProbeClick(ULDWorkshop::EHit::Stat,INDEX_NONE,2,true);
    Bar->FlushNow();
    TestTrue(TEXT("A right click with nothing staged refunds nothing on the field"),Sent.Num()==2&&Workshop->View().Stats[2].Points==2);
    Wheel(Workshop,Wedge1,1.f);
    Workshop->PinRing(false);
    Frame();
    TestTrue(TEXT("Release sends one allocation for the points left in the draft"),
        Sent.Num()==3&&Only(Sent.Last(),ELDBuildCommandKind::AllocatePoints,1));

    Workshop->PinRing(true,FVector2D(720.,480.));
    Frame();
    Wheel(Workshop,Wedge1,-1.f);
    Wheel(Workshop,Wedge1,1.f);
    Wheel(Workshop,Wedge1,-1.f);Wheel(Workshop,Wedge1,-1.f);
    TestTrue(TEXT("A new hold cannot undo a point already submitted before the receipt"),
        Workshop->View().Stats[1].Points==3&&Workshop->View().Unspent==2);
    Workshop->PinRing(false);
    Frame();
    TestEqual(TEXT("Releasing a fully undone draft sends no command"),Sent.Num(),3);

    FLDSubmitResult Ack;
    Ack.Generation=1;Ack.Family=ELDGrowthFamily::Build;Ack.RequestId=1;
    Ack.Status=ELDAdmissionStatus::Final;Ack.bHasBuildReceipt=true;
    Ack.BuildReceipt.Header.Outcome=ELDReceiptOutcome::Applied;
    Ack.BuildReceipt.Header.Revisions.bHasBuild=true;Ack.BuildReceipt.Header.Revisions.BuildRevision=4;
    Bar->HandleSubmit(Ack);
    View.BuildRevision=4;View.StatPoints[1].Points=3;View.UnspentPoints=2;
    Input.Stage=LDProgression::EMatchStage::Rest;
    Workshop->PinRing(true,FVector2D(720.,480.));
    Frame();
    Wheel(Workshop,Wedge1,-1.f);
    TestTrue(TEXT("The ring cannot undo committed points even in rest"),Workshop->View().Stats[1].Points==3&&Workshop->View().Unspent==2);
    Wheel(Workshop,Wedge1,1.f);
    ++View.Life;
    Frame();
    Workshop->PinRing(false);
    Frame();
    TestEqual(TEXT("A draft from an old life never submits"),Sent.Num(),3);
    // The band uses the cell beneath the wheel event.
    bAccept=false;
    Bar->PinHover(2);Frame();
    TestEqual(TEXT("The pinned cell is the band's current hover"),Bar->HoverIndex(),2);
    Wheel(Bar,CentreOf(Bar->CellBox(0)),1.f);
    TestTrue(TEXT("Wheel up over a band cell allocates that cell's stat, not the pinned hover"),
        Sent.Num()==4&&Only(Sent.Last(),ELDBuildCommandKind::AllocatePoints,0));
    return true;
}
// The hover card's formulas with every equation spelled out, as with Alt held.
static LDHUD::FCardFormula HudFullFormula(const FLDDemoContentDefinitions* Content,FName Card,const LDHUD::FCardStats& Stats,int32 Copies,
    const FLDDemoTargetDefinition* NonAttack=nullptr,const ELDDemoTargetMode* HostMode=nullptr,uint8 HostShape=0xFF)
{
    return LDHUD::CardFormula(Content,Card,Stats,Copies,NonAttack,HostMode,HostShape,true);
}
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FLDHUDCardClarityTest,"Lockdown.Rules.HUDCardClarity",EAutomationTestFlags::EditorContext|EAutomationTestFlags::EngineFilter)
bool FLDHUDCardClarityTest::RunTest(const FString& Parameters)
{
    // A card reads in seconds: its hover gives results with what raises them (the equations wait for Alt), its face tags say
    // where it goes, what raises it and what it costs, and its foot lines name the recipes and partners it goes with.
    TSharedPtr<const FLDDemoContentSnapshot> Catalog;
    if(!LDTestApprovedFixture::Read(*this,Catalog)){return false;}
    const FLDDemoContentDefinitions& Content=Catalog->Get();
    LDTestApprovedDisplay::FScopedTable Table;if(!Table.RegisterApproved(*this,Content)){return false;}
    LDHUD::FCardStats Stats;Stats.Level=8;Stats.ADP2=20000;Stats.APP2=30000;Stats.MaxHPP2=250000;Stats.BonusMaxHPP2=100000;Stats.ResistP2=6000;
    Stats.AttackSpeedP2=12000;Stats.MoveSpeedP2=45000;Stats.CurrentShieldP2=20000;
    int32 Folded=0;
    for(const FLDDemoCardDefinition& Card:Content.Cards)
    {
        const FName Id(*Card.Id);
        const LDHUD::FCardFormula Short=LDHUD::CardFormula(&Content,Id,Stats,1),Full=HudFullFormula(&Content,Id,Stats,1);
        TestEqual(Card.Id+TEXT(": one total per line"),Short.Totals.Num(),Short.Lines.Num());
        TestFalse(Card.Id+TEXT(": no equation without Alt: ")+FString::Join(Short.Lines,TEXT(" | "))+FString::Join(Short.Costs,TEXT(" | ")),
            (FString::Join(Short.Lines,TEXT("|"))+FString::Join(Short.Costs,TEXT("|"))).Contains(TEXT(" = ")));
        TestFalse(Card.Id+TEXT(": the whole equations fold nothing"),Full.bFolded);
        TestTrue(Card.Id+TEXT(": a folded line has an equation behind it"),!Short.bFolded||Short.Lines!=Full.Lines||Short.Costs!=Full.Costs);
        Folded+=Short.bFolded?1:0;
        for(int32 Index=0;Index<Short.Lines.Num();++Index)
        {
            if(!Short.Totals[Index].IsEmpty()){TestTrue(Card.Id+TEXT(": the line states its total: ")+Short.Lines[Index],Short.Lines[Index].Contains(Short.Totals[Index]));}
        }
        const LDHUD::FCardQuickTags Tags=LDHUD::CardQuickTags(&Content,Id);
        TestTrue(Card.Id+TEXT(": its place and stat point: ")+Tags.PlaceBadge,
            Tags.PlaceBadge.StartsWith(Card.Form==ELDCardForm::Build?TEXT("技能 · "):TEXT("本体 · "))&&Tags.PlaceBadge.EndsWith(TEXT("+1")));
        TestTrue(Card.Id+TEXT(": at most two raises"),Tags.ScaleTags.Num()<=2&&Algo::AllOf(Tags.ScaleTags,[](const FString& Tag){return Tag.StartsWith(TEXT("↑"));}));
        const FString Costs=FString::Join(Tags.CostTags,TEXT(" "));
        for(const FString& Each:Short.FlatCosts)
        {
            const FString Want=Each.Replace(TEXT("劲耗"),LDTerms::Momentum).Replace(TEXT(" "),TEXT(""));
            TestTrue(Card.Id+TEXT(": the face names the cost ")+Want+TEXT(": ")+Costs,Tags.CostTags.Contains(Want));
        }
        const TArray<FString> Goes=LDHUD::CardSynergyLines(Content,Id,FLDProgressionView());
        TestTrue(Card.Id+TEXT(": at most two recipes and one partner line"),Goes.Num()<=3);
    }
    TestTrue(TEXT("Most cards fold an equation"),Folded>Content.Cards.Num()/3);
    const auto Tags=[&Content](const TCHAR* Card){return LDHUD::CardQuickTags(&Content,FName(Card));};
    TestTrue(TEXT("连珠炮 grows with attack speed and names no exclusion"),Tags(TEXT("build_rapid_fire")).ScaleTags.Contains(FString(TEXT("↑攻速+发数")))
        &&!Tags(TEXT("build_rapid_fire")).CostTags.ContainsByPredicate([](const FString& Tag){return Tag.StartsWith(TEXT("互斥"));}));
    TestTrue(TEXT("血契 pays with health"),Tags(TEXT("build_blood_pact")).CostTags.Contains(FString(TEXT("生命代付"))));
    TestTrue(TEXT("蓄力 is not limited to one copy"),!Tags(TEXT("build_charge")).CostTags.Contains(FString(TEXT("限1张"))));
    TestTrue(TEXT("剜肉 reads the target's health, not its owner's"),!Tags(TEXT("build_gouge")).ScaleTags.Contains(FString(TEXT("↑"))+LDTerms::MaxHealth()));
    // The recipes: the one with its other card in hand comes first and says so; a card of a body recipe has its line too.
    {
        FLDProgressionView Own;Own.bValid=true;
        FLDCardInstanceView& Gravity=Own.Cards.AddDefaulted_GetRef();Gravity.Serial=1;Gravity.DefinitionId=TEXT("build_gravity");
        const TArray<FString> Mine=LDHUD::CardSynergyLines(Content,TEXT("build_mine"),Own);
        TestTrue(TEXT("地雷 with 引力 in hand leads with 陷坑: ")+FString::Join(Mine,TEXT(" | ")),!Mine.IsEmpty()&&Mine[0].StartsWith(TEXT("配方："))
            &&Mine[0].Contains(TEXT("引力（已有）"))&&Mine[0].Contains(TEXT("【陷坑】")));
        const TArray<FString> Hide=LDHUD::CardSynergyLines(Content,TEXT("card_spiky_hide"),Own);
        TestTrue(TEXT("扎手 names its body recipe"),Hide.Num()==1&&Hide[0].Contains(TEXT("【滚刀刺猬】")));
        const TArray<FString> Kick=LDHUD::CardSynergyLines(Content,TEXT("build_ball_kick"),Own);
        // PO-approved design change 2026-12-20: 拿你当球踢 carries its own small push, so it needs no mover first.
        TestTrue(TEXT("拿你当球踢 needs no card that moves the enemy: ")+FString::Join(Kick,TEXT(" | ")),
            !Kick.ContainsByPredicate([](const FString& Line){return Line.StartsWith(TEXT("需要前置："));}));
        const TArray<FString> Strike=LDHUD::CardSynergyLines(Content,TEXT("build_shield_strike"),Own);
        TestTrue(TEXT("盾厚拳硬 names shield partners: ")+FString::Join(Strike,TEXT(" | ")),
            Strike.ContainsByPredicate([](const FString& Line){return Line.StartsWith(TEXT("护盾拍档："));}));
    }
    // A slot's comparison: only what changes, the cost only when it does, then the recipe.
    {
        LDHUD::FCraftSlotPreview Slot;Slot.Key=TEXT("Q");Slot.Name=TEXT("地雷");Slot.Fit=LDHUD::ECraftFit::Fits;
        Slot.Changes={TEXT("伤害 45 → 185"),TEXT("范围 2 米 → 2.5 米"),TEXT("眩晕 0.5 秒 → 0.8 秒"),TEXT("劲耗 34 → 46")};Slot.RecipeName=TEXT("陷坑");
        Slot.After=TEXT("装上后 劲 46");
        TestEqual(TEXT("A fitting slot reads as deltas"),Slot.Line(),FString(TEXT("[Q 地雷] 伤害 +140 · 范围 +25% · 眩晕 +0.3 秒（劲 34→46） ★配成【陷坑】")));
        Slot.Changes={TEXT("陷阱 0 秒 → 8 秒")};Slot.RecipeName.Reset();
        TestEqual(TEXT("Something the skill did not have shows its whole figure"),Slot.Line(),FString(TEXT("[Q 地雷] 陷阱 8 秒")));
        Slot.Changes.Reset();
        TestEqual(TEXT("A slot with no number to show is the slot alone"),Slot.Line(),FString(TEXT("[Q 地雷]")));
        Slot.Fit=LDHUD::ECraftFit::Terms;Slot.Reason=TEXT("缺少位移");
        TestEqual(TEXT("A refusing slot says why"),Slot.Line(),FString(TEXT("[Q 地雷] × 缺少位移")));
    }
    return true;
}
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FLDHUDCardFormulaTest,"Lockdown.Rules.HUDCardFormula",EAutomationTestFlags::EditorContext|EAutomationTestFlags::EngineFilter)
bool FLDHUDCardFormulaTest::RunTest(const FString& Parameters)
{
    // The hover card's live formulas over the approved catalog: a bleed card's total (level-grown base + AD share) with its
    // ticks, doubled by a second copy and grown by level; the damage-to-shield cap from max HP; the burn layers; and a
    // 非攻击 place that zeroes the damage as the server does.
    // A stat name missing from the display table shows its id and reports once per process, so whether this test sees the
    // report depends on the test order. A probe id no other test reads makes it occur either way.
    AddExpectedMessage(TEXT("LD_HUD_DISPLAY_TEXT_MISSING"),ELogVerbosity::Error,EAutomationExpectedMessageFlags::Contains,0,false);
    TSharedPtr<const FLDDemoContentSnapshot> Catalog;
    if(!LDTestApprovedFixture::Read(*this,Catalog)){return false;}
    const FLDDemoContentDefinitions& Content=Catalog->Get();
    {FString ProbeText;LDHUD::ContentText(&Content,TEXT("hud_card_formula_probe"),false,ProbeText);}
    // Round stats: 100 AD, 100 AP and 1000 max HP make each ratio's share its basis points in P2.
    LDHUD::FCardStats L1;L1.Level=1;L1.ADP2=10000;L1.APP2=10000;L1.MaxHPP2=100000;L1.BonusMaxHPP2=0;L1.ResistP2=0;
    LDHUD::FCardStats L10=L1;L10.Level=10;
    const auto Whole=[](int64 P2){return FString::Printf(TEXT("%lld"),(P2+50)/100);};
    FLDDemoTargetDefinition SelfTarget;SelfTarget.Mode=ELDDemoTargetMode::Self;
    const auto Find=[&](TFunctionRef<bool(const FLDDemoEffectDefinition&)> Match,const FLDDemoCardDefinition*& Card)
    {
        for(const FLDDemoCardDefinition& Each:Content.Cards)
        {
            for(const FLDDemoEffectDefinition& Effect:Each.Effects){if(Match(Effect)){Card=&Each;return;}}
        }
    };
    const auto Grown=[&](const FLDDemoCardDefinition& Card,uint8 Level,ELDDemoEffectOp Op)
    {
        FLDDemoAbilityValues Values;Values.Effects=Card.Effects;
        FLDDemoAbilityValues Out;
        LDSkillGrowth::GrowValues(Values,Content.Parameters.SkillGrowthPerLevelBp,Level,Out);
        for(const FLDDemoEffectDefinition& Effect:Out.Effects){if(Effect.GetOp()==Op){return Effect;}}
        return FLDDemoEffectDefinition();
    };
    const auto Line=[](const LDHUD::FCardFormula& Formula,const TCHAR* Prefix)
    {
        for(const FString& Each:Formula.Lines){if(Each.StartsWith(Prefix)){return Each;}}
        return FString();
    };
    // Bleed: per tick = base + AD share; ticks named; two copies add; level 10 grows the base.
    const FLDDemoCardDefinition* BleedCard=nullptr;
    Find([](const FLDDemoEffectDefinition& E){return E.GetOp()==ELDDemoEffectOp::Bleed&&E.ADRatioBp>0&&E.APRatioBp==0&&E.MaxHPRatioBp==0
        &&E.ArmorRatioBp==0&&E.ResistRatioBp==0;},BleedCard);
    if(TestNotNull(TEXT("The catalog has a bleed card scaled by AD alone"),BleedCard))
    {
        const FName Id(*BleedCard->Id);
        for(const LDHUD::FCardStats& Stats:{L1,L10})
        {
            const FLDDemoEffectDefinition Bleed=Grown(*BleedCard,Stats.Level,ELDDemoEffectOp::Bleed);
            const int64 Total=Bleed.BaseP2+Bleed.ADRatioBp;
            const FString At=FString::Printf(TEXT("%s L%d"),*BleedCard->Id,int32(Stats.Level));
            const LDHUD::FCardFormula One=HudFullFormula(&Content,Id,Stats,1);
            const FString OneLine=Line(One,TEXT("流血每层每跳 "));
            TestTrue(At+TEXT(": one copy ticks base + AD share: ")+OneLine,OneLine.StartsWith(FString(TEXT("流血每层每跳 "))+Whole(Total)+TEXT(" = ")));
            TestTrue(At+TEXT(": the line names the ticks"),OneLine.Contains(FString::Printf(TEXT("每层跳 %d 次"),Bleed.Count)));
            TestTrue(At+TEXT(": one copy has no stack line"),One.Stack.IsEmpty());
            const LDHUD::FCardFormula Two=HudFullFormula(&Content,Id,Stats,2);
            const FString TwoLine=Line(Two,TEXT("流血每层每跳 "));
            // Phase 2E 同名双卡: the second copy adds 65%.
            TestTrue(At+TEXT(": two copies add one and 65%: ")+TwoLine,TwoLine.StartsWith(FString(TEXT("流血每层每跳 "))+Whole(Total+Total/10000*6500+Total%10000*6500/10000)+TEXT(" = ")));
            TestTrue(At+TEXT(": two copies say ×2 and the 65% share as the amber 折算 badge with the copies' total"),
                Two.Stack==TEXT("叠加 ×2 · 第2张起【折算 ×65% → 合计 ×1.65】"));
            const LDHUD::FCardFormula Off=HudFullFormula(&Content,Id,Stats,2,&SelfTarget);
            TestTrue(At+TEXT(": a 非攻击 place shows no bleed number"),Line(Off,TEXT("流血每层每跳")).IsEmpty());
            TestTrue(At+TEXT(": a 非攻击 place says the damage does not apply"),
                Off.Lines.ContainsByPredicate([](const FString& L){return L.Contains(TEXT("伤害不生效"));})&&!Off.Stack.Contains(TEXT("生效中")));
        }
        if(Content.Parameters.SkillGrowthPerLevelBp>0&&Grown(*BleedCard,1,ELDDemoEffectOp::Bleed).BaseP2>0)
        {
            TestNotEqual(TEXT("Level 10 grows the bleed per tick"),Line(HudFullFormula(&Content,Id,L1,1),TEXT("流血每层每跳 ")),
                Line(HudFullFormula(&Content,Id,L10,1),TEXT("流血每层每跳 ")));
        }
    }
    // Damage to shield: the cap is its share of max HP, doubled by a second copy.
    const FLDDemoCardDefinition* ShieldCard=nullptr;
    Find([](const FLDDemoEffectDefinition& E){return E.GetOp()==ELDDemoEffectOp::OverhealShield&&E.RatioBp>0;},ShieldCard);
    if(TestNotNull(TEXT("The catalog has a damage-to-shield card"),ShieldCard))
    {
        const FLDDemoEffectDefinition Shield=Grown(*ShieldCard,1,ELDDemoEffectOp::OverhealShield);
        for(const int32 Copies:{1,2})
        {
            const FString Text=Line(HudFullFormula(&Content,FName(*ShieldCard->Id),L1,Copies),TEXT("每次直接命中转盾 "));
            const int64 CapP2=10*int64(Copies)*Shield.SecondaryRatioBp;
            TestTrue(FString::Printf(TEXT("%d copies: the cap is the max-HP share: %s"),Copies,*Text),
                Text.Contains(FString(TEXT("上限 "))+Whole(CapP2)+TEXT(" = "))&&Text.Contains(TEXT("(1000)")));
        }
    }
    LDHUD::FCardStats ShieldStats=L1;
    const FName ShieldStrike(TEXT("build_shield_strike"));
    ShieldStats.CurrentShieldP2=20000;
    TestTrue(TEXT("Shield damage shows the current pre-mitigation amount"),
        Line(HudFullFormula(&Content,ShieldStrike,ShieldStats,1),TEXT("当前减伤前额外伤害 ")).Contains(TEXT("50 = 护盾 200")));
    ShieldStats.CurrentShieldP2=40000;
    TestTrue(TEXT("Changing the owner's shield changes the detail number"),
        Line(HudFullFormula(&Content,ShieldStrike,ShieldStats,1),TEXT("当前减伤前额外伤害 ")).Contains(TEXT("100 = 护盾 400")));
    TestTrue(TEXT("An unavailable shield shows a formula, not an invented live amount"),
        Line(HudFullFormula(&Content,ShieldStrike,L1,1),TEXT("当前减伤前额外伤害 ")).IsEmpty());
    // A 战术专精 skill's gain reaches a shield card's number, as CraftTerms applies it.
    const FLDDemoCardDefinition* GuardCard=nullptr;
    Find([](const FLDDemoEffectDefinition& E){return E.GetOp()==ELDDemoEffectOp::Shield&&(E.BaseP2>0||E.APRatioBp>0);},GuardCard);
    if(GuardCard&&Content.Parameters.NonAttack.GainBp>0)
    {
        const FName Id(*GuardCard->Id);
        const FString Attack=Line(HudFullFormula(&Content,Id,L1,1),TEXT("护盾 "));
        const FString Quiet=Line(HudFullFormula(&Content,Id,L1,1,&SelfTarget),TEXT("护盾 "));
        TestTrue(TEXT("A 非攻击 Self place raises the shield number: ")+Attack+TEXT(" / ")+Quiet,!Quiet.IsEmpty()&&Quiet!=Attack);
    }
    // Burn: the layers a cast lays, added by copies.
    const FLDDemoCardDefinition* BurnCard=nullptr;
    Find([](const FLDDemoEffectDefinition& E){return E.GetOp()==ELDDemoEffectOp::Burn&&E.Count>0;},BurnCard);
    if(TestNotNull(TEXT("The catalog has a burn card"),BurnCard))
    {
        const FLDDemoEffectDefinition Burn=Grown(*BurnCard,1,ELDDemoEffectOp::Burn);
        const FString Text=Line(HudFullFormula(&Content,FName(*BurnCard->Id),L1,2),TEXT("灼烧每层每秒 "));
        TestTrue(TEXT("Two burn copies lay twice the layers: ")+Text,Text.Contains(FString::Printf(TEXT("· %d 层"),2*Burn.Count)));
    }
    const FLDDemoCardDefinition* StoreCard=nullptr;
    Find([](const FLDDemoEffectDefinition& E){return E.GetOp()==ELDDemoEffectOp::ShieldStore;},StoreCard);
    if(TestNotNull(TEXT("The catalog has a shield-store card"),StoreCard))
    {
        const FLDDemoEffectDefinition Store=Grown(*StoreCard,1,ELDDemoEffectOp::ShieldStore);
        const FString Text=Line(HudFullFormula(&Content,FName(*StoreCard->Id),L1,1),TEXT("额外结算："));
        const int64 FallbackP2=L1.MaxHPP2/10000*Store.MaxHPRatioBp+L1.MaxHPP2%10000*Store.MaxHPRatioBp/10000;
        TestTrue(TEXT("Shield-store detail shows its live fallback shield amount: ")+Text,
            Text.Contains(Whole(FallbackP2))&&Text.Contains(TEXT("最大生命"))&&Text.Contains(TEXT("破盾"))&&Text.Contains(TEXT("到期")));
    }
    const FLDDemoCardDefinition* TrapCard=nullptr;
    Find([](const FLDDemoEffectDefinition& E){return E.GetOp()==ELDDemoEffectOp::ContactTrap;},TrapCard);
    if(TestNotNull(TEXT("The catalog has a landmine card"),TrapCard))
    {
        const FLDDemoEffectDefinition Trap=Grown(*TrapCard,1,ELDDemoEffectOp::ContactTrap);
        // PO-approved design change 2026-12-20: the landmine is the spring trap; its line names the launch it gives.
        const FString Text=Line(HudFullFormula(&Content,FName(*TrapCard->Id),L1,1),TEXT("弹簧陷阱："));
        TestTrue(TEXT("Spring trap detail exposes trigger, launch radius, launch distance, and hit values: ")+Text,
            Text.Contains(TEXT("踩中半径 1 米"))&&Text.Contains(TEXT("弹飞半径 1.8 米"))&&Text.Contains(TEXT("2 米"))
                &&Text.Contains(TEXT("60%"))&&Trap.SecondaryRatioBp==6000);
    }
    const FLDDemoCardDefinition* AllInCard=nullptr;
    Find([](const FLDDemoEffectDefinition& E){return E.GetOp()==ELDDemoEffectOp::AllIn;},AllInCard);
    if(TestNotNull(TEXT("The catalog has an all-in card"),AllInCard))
    {
        const FLDDemoEffectDefinition AllIn=Grown(*AllInCard,1,ELDDemoEffectOp::AllIn);
        const FString Text=Line(HudFullFormula(&Content,FName(*AllInCard->Id),L1,1),TEXT("载荷倍率"));
        TestTrue(TEXT("All-in detail explains its live cost ratio and cap: ")+Text,
            Text.Contains(TEXT("实际付出劲"))&&Text.Contains(TEXT("当前技能劲耗"))
                &&Text.Contains(TEXT("250%"))&&AllIn.MultiplierBp==25000);
        // The release drops all_in when health pays (血契) or 分期 covers a shortfall (LDCombatActions: bHealthCost, bInstallment).
        TestTrue(TEXT("All-in detail names the two releases it does not work on: ")+Text,
            Text.Contains(TEXT("血契"))&&Text.Contains(TEXT("分期"))&&Text.Contains(TEXT("不生效"))&&!Text.Contains(TEXT("生命补")));
        TestTrue(TEXT("The all-in effect line agrees"),LDHUD::EffectLine(AllIn).Contains(TEXT("不生效"))&&!LDHUD::EffectLine(AllIn).Contains(TEXT("生命补")));
    }
    const FLDDemoCardDefinition* HpCostCard=nullptr;
    Find([](const FLDDemoEffectDefinition& E){return E.GetOp()==ELDDemoEffectOp::HpCost;},HpCostCard);
    if(TestNotNull(TEXT("The catalog has a health-cost card"),HpCostCard))
    {
        const FLDDemoEffectDefinition Cost=Grown(*HpCostCard,1,ELDDemoEffectOp::HpCost);
        const FName Id(*HpCostCard->Id);
        const FString One=Line(HudFullFormula(&Content,Id,L1,1),TEXT("技能成本每 1 劲"));
        const FString Two=Line(HudFullFormula(&Content,Id,L1,2),TEXT("技能成本每 1 劲"));
        TestTrue(TEXT("Health replaces the entire momentum cost: ")+One,
            One.Contains(TEXT("生命 3 = 0.3%")) && One.Contains(TEXT("不消耗劲")));
        TestTrue(TEXT("Paying with health turns all-in off: ")+One,One.Contains(TEXT("梭哈不生效")));
        TestTrue(TEXT("Two copies double the displayed share and amount: ")+Two,
            Two.Contains(TEXT("生命 6 = 0.6%")) && Two.Contains(TEXT("不消耗劲")));
        TestTrue(TEXT("The effect description says replacement, not shortfall"),
            LDHUD::EffectLine(Cost).Contains(TEXT("改付")) && !LDHUD::EffectLine(Cost).Contains(TEXT("每缺")));
    }
    // The hover lines say what the runtime does (friction audit): 记在账上 lands the release and records a damage share that
    // is paid on a basic hit or at expiry; 火上浇油 adds a burst and keeps the ticks; 千斤重锤 adds damage and knockback; 大块头
    // adds its self-area rider; 死扛 caps each hit at one point; 挪地盘 has a line.
    const auto CardWith=[&](ELDDemoEffectOp Wanted)
    {
        const FLDDemoCardDefinition* Card=nullptr;
        Find([Wanted](const FLDDemoEffectDefinition& E){return E.GetOp()==Wanted;},Card);
        return Card;
    };
    if(const FLDDemoCardDefinition* TabCard=CardWith(ELDDemoEffectOp::Tab))
    {
        const FString Text=Line(HudFullFormula(&Content,FName(*TabCard->Id),L1,1),TEXT("命中照常生效"));
        TestTrue(TEXT("The tab line: the hit lands, a share is paid on a basic hit or at expiry: ")+Text,
            Text.Contains(TEXT("普攻"))&&Text.Contains(TEXT("到期"))&&!Text.Contains(TEXT("只打伤害")));
    }
    if(const FLDDemoCardDefinition* FuelCard=CardWith(ELDDemoEffectOp::FuelTheFire))
    {
        const FString Text=Line(HudFullFormula(&Content,FName(*FuelCard->Id),L1,1),TEXT("普攻每拳让目标身上"));
        TestTrue(TEXT("Fuel adds a burst and keeps the ticks: ")+Text,Text.Contains(TEXT("额外跳"))&&Text.Contains(TEXT("照常"))&&!Text.Contains(TEXT("提前结算")));
    }
    if(const FLDDemoCardDefinition* MalletCard=CardWith(ELDDemoEffectOp::HeavyMallet))
    {
        const LDHUD::FCardFormula Mallet=HudFullFormula(&Content,FName(*MalletCard->Id),L1,1);
        const FString Text=Line(Mallet,TEXT("攻速超过"));
        TestTrue(TEXT("Heavy mallet names the third punch's damage and push and its cap: ")+Text,Text.Contains(TEXT("第三拳伤害和击退"))&&Text.Contains(TEXT("最多")));
        TestTrue(TEXT("Heavy mallet names its wall stun and no certain crit"),Mallet.Lines.ContainsByPredicate([](const FString& L){return L.Contains(TEXT("改为眩晕"))&&L.Contains(TEXT("0.6"));})
            &&!Mallet.Lines.ContainsByPredicate([](const FString& L){return L.Contains(TEXT("必定暴击"));}));
    }
    if(const FLDDemoCardDefinition* CrushCard=CardWith(ELDDemoEffectOp::TonnageCrush))
    {
        const FString Text=Line(HudFullFormula(&Content,FName(*CrushCard->Id),L1,1),TEXT("第三拳追加伤害"));
        TestTrue(TEXT("Tonnage crush names its self-area rider: ")+Text,Text.Contains(TEXT("以你为中心的范围技能")));
    }
    if(const FLDDemoCardDefinition* StandCard=CardWith(ELDDemoEffectOp::LastStand))
    {
        const FString Text=Line(HudFullFormula(&Content,FName(*StandCard->Id),L1,1),TEXT("生命低于"));
        TestTrue(TEXT("Last stand states the one-point cap: ")+Text,Text.Contains(TEXT("最多打掉 1 点")));
    }
    if(const FLDDemoCardDefinition* TurfCard=CardWith(ELDDemoEffectOp::GroundRelocate))
    {
        TestFalse(TEXT("Move turf has a formula line"),Line(HudFullFormula(&Content,FName(*TurfCard->Id),L1,1),TEXT("冲刺结束时")).IsEmpty());
    }
    // 破防 and 灼烧 explain themselves with the content's numbers.
    {
        const TArray<FString> Tuned=LDHUD::KeywordLines({LDTerms::Breach,LDTerms::Burn},&Content.Parameters);
        TestTrue(TEXT("Breach and burn keyword lines read the content: ")+FString::Join(Tuned,TEXT(" | ")),Tuned.Num()==2
            &&Tuned[0].Contains(FString::Printf(TEXT("最多 %lld 层"),Content.Parameters.BreachMaxStacks))
            &&Tuned[1].Contains(FString::Printf(TEXT("最多 %lld 层"),Content.Parameters.BurnMaxStacks))&&Tuned[1].Contains(TEXT("加上限")));
    }
    const FLDDemoCardDefinition* HpDamageCard=nullptr;
    Find([](const FLDDemoEffectDefinition& E){return E.GetOp()==ELDDemoEffectOp::HpDamage;},HpDamageCard);
    if(TestNotNull(TEXT("The catalog has a max/current-health damage card"),HpDamageCard))
    {
        const LDHUD::FCardFormula One=HudFullFormula(&Content,FName(*HpDamageCard->Id),L1,1);
        const LDHUD::FCardFormula Two=HudFullFormula(&Content,FName(*HpDamageCard->Id),L1,2);
        TestTrue(TEXT("Health damage shows both target health terms and the non-contender cap"),
            Line(One,TEXT("每拳额外伤害 = ")).Contains(TEXT("目标最大生命 × 0.6% + 目标当前生命 × 0.6% · 非参赛单位上限 32")));
        TestTrue(TEXT("Health damage copies add both shares and the cap"),
            Line(Two,TEXT("每拳额外伤害 = ")).Contains(TEXT("目标最大生命 × 1.2% + 目标当前生命 × 1.2% · 非参赛单位上限 64")));
    }
    const FLDDemoCardDefinition* CrashCard=nullptr;
    Find([](const FLDDemoEffectDefinition& E){return E.GetOp()==ELDDemoEffectOp::PushCrash;},CrashCard);
    if(TestNotNull(TEXT("The catalog has a push-crash damage card"),CrashCard))
    {
        const FString Text=Line(HudFullFormula(&Content,FName(*CrashCard->Id),L1,1),TEXT("撞击伤害 "));
        TestTrue(TEXT("Push-crash shows live damage and both stun durations: ")+Text,
            Text.Contains(TEXT("撞击伤害 60 = 30 + 30% 攻击力 (100)"))
                &&Text.Contains(TEXT("撞人眩晕 0.6 秒"))&&Text.Contains(TEXT("钉墙升级为眩晕 0.6 秒（撞墙时剩余推距至少 0.8 米）")));
    }
    const FLDDemoCardDefinition* ImpactCard=nullptr;
    Find([](const FLDDemoEffectDefinition& E){return E.GetOp()==ELDDemoEffectOp::ImpactMagic;},ImpactCard);
    if(TestNotNull(TEXT("The catalog has an AP collision-damage card"),ImpactCard))
    {
        const FString Text=Line(HudFullFormula(&Content,FName(*ImpactCard->Id),L1,1),TEXT("碰撞伤害 "));
        TestTrue(TEXT("AP collision damage is computed against current AP: ")+Text,
            Text.Contains(TEXT("碰撞伤害 40 = 40% 技能强度 (100)")));
    }
    const FLDDemoCardDefinition* SpendCard=nullptr;
    Find([](const FLDDemoEffectDefinition& E){return E.GetOp()==ELDDemoEffectOp::ShieldSpend;},SpendCard);
    if(TestNotNull(TEXT("The catalog has a shield-spend card"),SpendCard))
    {
        const FString One=Line(HudFullFormula(&Content,FName(*SpendCard->Id),L1,1),TEXT("命中追加伤害 = "));
        const FString Two=Line(HudFullFormula(&Content,FName(*SpendCard->Id),L1,2),TEXT("命中追加伤害 = "));
        TestTrue(TEXT("Shield spend explains that the damage consumes the current shield"),One.Contains(TEXT("当前护盾 × 100%"))
            &&One.Contains(TEXT("消耗等量护盾")));
        TestTrue(TEXT("Shield-spend copies cap at the available shield"),Two.Contains(TEXT("当前护盾 × 100%")));
    }
    const FLDDemoCardDefinition* FlightAmpCard=nullptr;
    Find([](const FLDDemoEffectDefinition& E){return E.GetOp()==ELDDemoEffectOp::ProjectileFlightAmp;},FlightAmpCard);
    if(TestNotNull(TEXT("The catalog has a flight-distance damage card"),FlightAmpCard))
    {
        const FString Text=Line(HudFullFormula(&Content,FName(*FlightAmpCard->Id),L1,1),TEXT("飞行命中伤害："));
        TestTrue(TEXT("Flight damage shows its whole-distance step and cap: ")+Text,
            Text.Contains(TEXT("每完整飞行 1 米 +6%"))&&Text.Contains(TEXT("每份上限 60%")));
    }
    const FLDDemoCardDefinition* TallyCard=nullptr;
    Find([](const FLDDemoEffectDefinition& E){return E.GetOp()==ELDDemoEffectOp::TallyDouble;},TallyCard);
    if(TestNotNull(TEXT("The catalog has a tally-double card"),TallyCard))
    {
        const FString One=Line(HudFullFormula(&Content,FName(*TallyCard->Id),L1,1),TEXT("普攻累计打中"));
        const FString Two=Line(HudFullFormula(&Content,FName(*TallyCard->Id),L1,2),TEXT("普攻累计打中"));
        // The whole package and its stuns double (LDCombatSourceRules::FLDReleaseGrowth::AmpBp).
        TestTrue(TEXT("Tally shows the next-release condition"),One.Contains(TEXT("普攻累计打中 20 下后，下一次放的技能（哪个都行）载荷与眩晕时长 ×2 并清零")));
        TestTrue(TEXT("A second tally copy lowers its threshold"),Two.Contains(TEXT("普攻累计打中 19 下后，下一次放的技能（哪个都行）载荷与眩晕时长 ×2 并清零")));
    }
    const FLDDemoCardDefinition* LowHpCard=nullptr;
    Find([](const FLDDemoEffectDefinition& E){return E.GetOp()==ELDDemoEffectOp::LowHpAmp;},LowHpCard);
    if(TestNotNull(TEXT("The catalog has a low-health scaling card"),LowHpCard))
    {
        const FString Text=Line(HudFullFormula(&Content,FName(*LowHpCard->Id),L1,2),TEXT("每损失完整"));
        TestTrue(TEXT("Low-health scaling shows the per-ten-percent step and copy total: ")+Text,
            Text.Contains(TEXT("每损失完整 10% 生命，技能载荷与眩晕时长 +12%，最多 10 档")));
    }
    const FLDDemoCardDefinition* ChargeCard=nullptr;
    Find([](const FLDDemoEffectDefinition& E){return E.GetOp()==ELDDemoEffectOp::Charge;},ChargeCard);
    if(TestNotNull(TEXT("The catalog has a charge card"),ChargeCard))
    {
        const FString Text=Line(HudFullFormula(&Content,FName(*ChargeCard->Id),L1,1),TEXT("蓄力完成："));
        TestTrue(TEXT("Charge shows the loaded package, reach, and movement tradeoff: ")+Text,
            Text.Contains(TEXT("技能载荷倍率 = 100% + 80% = 180%"))&&Text.Contains(TEXT("范围、距离与击退 +80%"))
                &&Text.Contains(TEXT("前摇期间移速 -40%")));
    }
    // A flight speed or push distance scaled by move speed reads in metres (move speed itself reads in m/s).
    const FLDDemoCardDefinition* FlightScaleCard=nullptr;
    Find([](const FLDDemoEffectDefinition& E){return E.GetOp()==ELDDemoEffectOp::StatScale&&ELDSkillScaleStat(E.ScaleStat)==ELDSkillScaleStat::MoveSpeed
        &&(ELDSkillScaleTerm(E.ScaleTerm)==ELDSkillScaleTerm::FlightSpeed||ELDSkillScaleTerm(E.ScaleTerm)==ELDSkillScaleTerm::KnockbackDistance);},FlightScaleCard);
    if(TestNotNull(TEXT("The catalog has a move-speed flight or push scaling card"),FlightScaleCard))
    {
        const LDHUD::FCardFormula Formula=HudFullFormula(&Content,FName(*FlightScaleCard->Id),L1,1);
        const FString Flight=FString::Join(Formula.Lines,TEXT(" "));
        TestTrue(TEXT("Flight speed is independent of the charged push: ")+Flight,
            Flight.Contains(TEXT("米/秒"))&&Flight.Contains(TEXT("站着不动，推拉距离不变"))&&Flight.Contains(TEXT("2.4 米")));
        LDHUD::FCardStats Moving=L1;
        Moving.MoveSpeedP2=31000;
        const auto Charged=HudFullFormula(&Content,FName(*FlightScaleCard->Id),Moving,2);
        TestTrue(TEXT("Two copies at 3.1 m/s share the same run"),FString::Join(Charged.Lines,TEXT(" ")).Contains(TEXT("1.86 米")));
    }
    // A momentum refund card states the per-release cap; an on-hit trigger card states that only the skill's own hit counts.
    const FLDDemoCardDefinition* RefundCard=nullptr;
    Find([](const FLDDemoEffectDefinition& E){return E.GetOp()==ELDDemoEffectOp::MomentumSteal||E.GetOp()==ELDDemoEffectOp::ReactionMomentum;},RefundCard);
    if(TestNotNull(TEXT("The catalog has a momentum refund card"),RefundCard))
    {
        TestFalse(TEXT("A refund card says its refunds stop at the momentum the release cost"),
            Line(HudFullFormula(&Content,FName(*RefundCard->Id),L1,1),TEXT("一次释放回的劲合计不超过这次的耗劲")).IsEmpty());
    }
    const FLDDemoCardDefinition* HitTriggerCard=nullptr;
    Find([](const FLDDemoEffectDefinition& E){return E.GetOp()==ELDDemoEffectOp::SetupMark||E.GetOp()==ELDDemoEffectOp::HitHasteOther;},HitTriggerCard);
    if(TestNotNull(TEXT("The catalog has an on-hit trigger card"),HitTriggerCard))
    {
        TestFalse(TEXT("An on-hit trigger card says extra hits do not trigger it"),
            Line(HudFullFormula(&Content,FName(*HitTriggerCard->Id),L1,1),TEXT("只有技能本身的命中才触发")).IsEmpty());
    }
    TestTrue(TEXT("The taunt keyword says camp monsters ignore it"),
        LDHUD::KeywordLines({FString(LDTerms::Taunt)},nullptr).ContainsByPredicate([](const FString& Each){return Each.Contains(TEXT("对野怪无效"));}));
    {
        FLDCombatAttributeRowView AttackSpeed;
        AttackSpeed.Attribute=uint8(ELDProjectedAttribute::AttackSpeed);
        AttackSpeed.Final.Numerator=5;
        AttackSpeed.Final.Denominator=4;
        TArray<FLDCombatAttributeRowView> Attributes;
        Attributes.Add(AttackSpeed);
        const LDHUD::FCardStats Projected=LDHUD::CardStatsOf(1,Attributes);
        TestEqual(TEXT("Card stats use the exact projected attacks-per-second scale"),Projected.AttackSpeedP2,int64(12500));
        const FLDDemoCardDefinition* ScaleCard=nullptr;
        Find([](const FLDDemoEffectDefinition& E){return E.GetOp()==ELDDemoEffectOp::StatScale
            &&ELDSkillScaleTerm(E.ScaleTerm)==ELDSkillScaleTerm::Damage
            &&ELDSkillScaleStat(E.ScaleStat)==ELDSkillScaleStat::AttackSpeed;},ScaleCard);
        // Phase 2E: 连珠炮 no longer adds damage by attack speed; attack speed buys its barrage a fourth shot instead.
        TestNull(TEXT("No card scales damage by attack speed any more"),ScaleCard);
        const FString Barrage=FString::Join(HudFullFormula(&Content,FName(TEXT("build_rapid_fire")),L1,1).Lines,TEXT(" | "));
        TestTrue(TEXT("连珠炮 names its shots, the attack-speed step and how it combines: ")+Barrage,
            Barrage.Contains(TEXT("一共 3 发"))&&Barrage.Contains(TEXT("72 次/分钟"))&&Barrage.Contains(TEXT("4 发"))
            &&Barrage.Contains(TEXT("可与再来一遍、天女散花同装"))&&!Barrage.Contains(TEXT("互斥")));
    }
    // Rule A: a build card's term its host has no use for is named as inert there (泼水's larger area on a locked skill that leaves
    // nothing under its target; 站远点照样抽你's reach and speed on a self skill whose caster does not move).
    const ELDDemoTargetMode Locked=ELDDemoTargetMode::Unit,Thrown=ELDDemoTargetMode::GroundPoint,Self=ELDDemoTargetMode::Self;
    const uint8 Bare=0,Area=uint8(ELDSkillHost::Area),Moves=uint8(ELDSkillHost::SelfMove);
    TestEqual(TEXT("泼水 on a bare locked skill: its larger area is inert"),
        HudFullFormula(&Content,FName(TEXT("build_soak")),L1,1,nullptr,&Locked,Bare).Inert,FString(TEXT("范围更大")));
    TestTrue(TEXT("泼水 on a locked skill that leaves a wall: every part acts"),
        HudFullFormula(&Content,FName(TEXT("build_soak")),L1,1,nullptr,&Locked,Area).Inert.IsEmpty());
    TestTrue(TEXT("泼水 on a thrown skill: every part acts"),HudFullFormula(&Content,FName(TEXT("build_soak")),L1,1,nullptr,&Thrown,Bare).Inert.IsEmpty());
    TestEqual(TEXT("站远点照样抽你 on a thrown skill: only its speed is inert"),
        HudFullFormula(&Content,FName(TEXT("card_long_reach")),L1,1,nullptr,&Thrown,Bare).Inert,FString(TEXT("更快")));
    TestEqual(TEXT("站远点照样抽你 on a self skill without a move: both are inert"),
        HudFullFormula(&Content,FName(TEXT("card_long_reach")),L1,1,nullptr,&Self,Bare).Inert,FString(TEXT("更远、更快")));
    TestTrue(TEXT("站远点照样抽你 on a self skill that dashes: every part acts"),
        HudFullFormula(&Content,FName(TEXT("card_long_reach")),L1,1,nullptr,&Self,Moves).Inert.IsEmpty());
    // TX-00: the hover detail names the numbers the face leaves out (gates, thresholds, shares, counts).
    {
        const auto Says=[&](const TCHAR* Card,const TCHAR* Needle)
        {
            const LDHUD::FCardFormula Numbers=HudFullFormula(&Content,FName(Card),L1,1);
            const bool bFound=Numbers.Lines.ContainsByPredicate([Needle](const FString& Row){return Row.Contains(Needle);});
            TestTrue(FString::Printf(TEXT("%s shows %s: %s"),Card,Needle,*FString::Join(Numbers.Lines,TEXT(" | "))),bFound);
        };
        Says(TEXT("card_heavy_mallet"),TEXT("72 次/分钟"));
        Says(TEXT("card_hands_first"),TEXT("每秒 2 拳"));
        LDHUD::FCardStats Hands=L1;
        Hands.AttackSpeedP2=18000;Hands.AttackSpeedUncappedP2=23000;
        const auto Chance=[&](){return FString::Join(HudFullFormula(&Content,TEXT("card_hands_first"),Hands,1).Lines,TEXT(" "));};
        TestTrue(TEXT("Extra hits read the uncapped rate and the next full step"),Chance().Contains(TEXT("几率是 10%"))&&Chance().Contains(TEXT("还差 0.1 次/秒")));
        Hands.bHeavyMalletInstalled=true;
        TestTrue(TEXT("Mallet scales the actual chance, behind the amber 折算 badge"),Chance().Contains(TEXT("同装：【折算 ×25% → 2.5%】")));
        Hands.AttackSpeedUncappedP2=19999;
        TestTrue(TEXT("A partial step earns nothing"),Chance().Contains(TEXT("同装：【折算 ×25% → 0%】"))&&Chance().Contains(TEXT("还差 0.0001 次/秒")));
        {
            // P1-E: 千斤重锤 alone names the pairing share; with 先出手 on the body its conversion wears the amber 折算 badge
            // with the folded per-percent share.
            LDHUD::FCardStats Paired=L1;Paired.bHandsFirstInstalled=true;
            const FString Alone=FString::Join(HudFullFormula(&Content,TEXT("card_heavy_mallet"),L1,1).Lines,TEXT(" "));
            const FString Both=FString::Join(HudFullFormula(&Content,TEXT("card_heavy_mallet"),Paired,1).Lines,TEXT(" "));
            TestTrue(TEXT("Alone, 千斤重锤 says the pairing share without a badge: ")+Alone,!Alone.Contains(TEXT("【折算"))&&Alone.Contains(TEXT("同装时按 25%")));
            TestTrue(TEXT("Paired, 千斤重锤's conversion folds behind the badge: ")+Both,Both.Contains(TEXT("已和"))
                &&Both.Contains(TEXT("【折算 ×25% → 每 1% +")));
        }
        Says(TEXT("card_hang_on"),TEXT("15%"));
        Says(TEXT("build_contagion"),TEXT("2 跳"));
        Says(TEXT("build_refresh"),TEXT("60%"));
        Says(TEXT("build_refresh"),TEXT("40%"));
        Says(TEXT("build_flop"),TEXT("第三拳"));
        Says(TEXT("build_hit_back"),TEXT("30%"));
        Says(TEXT("build_hot_hand"),TEXT("65%"));
        Says(TEXT("build_iron_head"),TEXT("×2"));
        Says(TEXT("build_tonnage"),TEXT("1.6 米"));
        Says(TEXT("build_mend"),TEXT("35%"));
        Says(TEXT("build_guard"),TEXT("45%"));
        Says(TEXT("card_punch_heal"),TEXT("2.5%"));
        Says(TEXT("card_crowd_hit"),TEXT("+60%"));
        Says(TEXT("build_quick_brain"),TEXT("75%"));
        Says(TEXT("card_kill_streak"),TEXT("连胜赌注"));
        Says(TEXT("build_leech"),TEXT("35%"));
        Says(TEXT("card_practice"),TEXT("0.75%"));
    }
    // The hover says what the runtime does: focus stacks held in range, a pull card's push turned pull, the field-less cards'
    // runtime limits (ALDCombatDirector's constants, the reaction lock).
    {
        const auto All=[&](const TCHAR* Card,int32 Copies){return FString::Join(HudFullFormula(&Content,FName(Card),L1,Copies).Lines,TEXT(" | "));};
        const auto Shows=[&](const TCHAR* Card,int32 Copies,const FString& Needle)
        {
            const FString Text=All(Card,Copies);
            TestTrue(FString::Printf(TEXT("%s x%d shows %s: %s"),Card,Copies,*Needle,*Text),Text.Contains(Needle));
        };
        Shows(TEXT("card_heated_up"),1,TEXT("目标在 6 米内一直保留，离开后 2 秒 清空"));
        Shows(TEXT("card_heated_up"),1,TEXT("打别的敌人从 1 层重新叠"));
        for(const TCHAR* Pulling:{TEXT("build_gravity"),TEXT("build_hook")})
        {
            const FString Text=All(Pulling,1);
            TestTrue(FString::Printf(TEXT("%s shows its pull and no knockback line: %s"),Pulling,*Text),
                Text.Contains(TEXT("拉"))&&!Text.Contains(LDTerms::WorkshopKnockback));
        }
        Shows(TEXT("build_double_stall"),1,TEXT("墙、雷和区域也在你身边再放一份"));
        Shows(TEXT("build_double_stall"),2,TEXT("冲刺路径的元素地面持续 ×3"));
        Shows(TEXT("card_takedown"),1,FString::Printf(TEXT("助攻：回 30 %s，只刷新打中过他的技能 · 同一个技能 6 秒内最多被助攻刷新一次"),LDTerms::Momentum));
        Shows(TEXT("card_bump_reset"),1,TEXT("同一个目标 4 秒内只算一次"));
        Shows(TEXT("card_bump_reset"),1,TEXT("技能冲刺只刷新冷却"));
        Shows(TEXT("card_pass_through"),1,TEXT("每个敌人每次冲刺只打一次 · 这一下普攻不算连击"));
        Shows(TEXT("card_heavy_mallet"),1,TEXT("（按不封顶的攻速算）"));
        Shows(TEXT("build_wave"),1,TEXT("湿 → 冻 → 烫 → 馊 → 麻 → 湿"));
        Shows(TEXT("build_wave"),2,TEXT("从第二张牌起，每张再随机挂一种"));
        Shows(TEXT("build_wave"),1,TEXT("0.5 秒。这张牌补上的元素可以破例一次"));
        Shows(TEXT("build_juggle"),2,TEXT("落地后 0.75 秒内：这张牌只加 50% 伤害"));
        Shows(TEXT("build_gang"),1,TEXT("没有摆件可连，就连到你身上"));
        Shows(TEXT("build_demolish"),1,TEXT("敌人铺的区域会直接消失"));
        Shows(TEXT("build_rot"),1,TEXT("已经套上的盾不会变薄"));
        FLDDemoContentDefinitions Rot=Content;
        Rot.Parameters.Elements.RotMs=3500;
        Rot.Parameters.Elements.RotHealCutBp=1750;
        // P3-D: the ≤20-character face (content.json build_rot) with the same rot parameters.
        TestEqual(TEXT("The face follows the same rot parameters as the hover"),LDHUD::CardFace(TEXT("build_rot"),&Rot,L1).SentencePlain,
            FString(TEXT("馊3.5秒掉血，回血少17.5%，新盾少50%。")));
        Shows(TEXT("build_long_soak"),1,TEXT("反应照常触发"));
        Shows(TEXT("build_gift"),1,TEXT("被这一招直接打中的人最先粘上"));
    }
    // TX-01: the self costs a release pays read as costs, stacked as the craft merge stacks them.
    {
        const auto CostSays=[&](const TCHAR* Card,int32 Copies,const TCHAR* Needle)
        {
            const LDHUD::FCardFormula Numbers=HudFullFormula(&Content,FName(Card),L1,Copies);
            const bool bFound=Numbers.Costs.ContainsByPredicate([Needle](const FString& Row){return Row.Contains(Needle);});
            TestTrue(FString::Printf(TEXT("%s ×%d costs %s: %s"),Card,Copies,Needle,*FString::Join(Numbers.Costs,TEXT(" | "))),bFound);
        };
        CostSays(TEXT("build_pump"),1,TEXT("生命 40 = 4% × 最大生命 (1000)"));
        CostSays(TEXT("build_pump"),2,TEXT("8% × 最大生命"));
        CostSays(TEXT("build_blood_money"),1,TEXT("3% × 最大生命"));
        CostSays(TEXT("build_stance"),1,TEXT("移速 -30%，持续 3 秒"));
        CostSays(TEXT("build_desperado"),1,TEXT("3 秒内，自身受到别人的伤害 +15%"));
        // Review on #467: a self buff's numbers stack like the craft merge (a pure cut adds its window per copy).
        const LDHUD::FCardFormula TwoStances=HudFullFormula(&Content,FName(TEXT("build_stance")),L1,2);
        TestTrue(FString::Printf(TEXT("Two 扎马步 hold the cut twice as long: %s"),*FString::Join(TwoStances.Lines,TEXT(" | "))),
            TwoStances.Lines.ContainsByPredicate([](const FString& Row){return Row.Contains(TEXT("释放后 6 秒内"));}));
        TestTrue(TEXT("Copies of one ground last longer rather than leaving more grounds"),
            FString::Join(HudFullFormula(&Content,FName(TEXT("build_ice")),L1,1).Lines,TEXT(" ")).Contains(TEXT("多持续一倍")));
        // Review on #467: a blueprint knows only the level, so its formula keeps coefficients without evaluated values.
        LDHUD::FCardStats Scaling=L1;Scaling.bShowScalingFormula=true;
        const FString Coefficients=FString::Join(HudFullFormula(&Content,FName(TEXT("build_pump")),Scaling,1).Costs,TEXT(" | "));
        TestTrue(FString::Printf(TEXT("A blueprint cost keeps its share without a current value: %s"),*Coefficients),
            Coefficients.Contains(TEXT("4% × 最大生命"))&&!Coefficients.Contains(TEXT("(1000)"))&&!Coefficients.Contains(TEXT("生命 40")));
        TestTrue(TEXT("A plain cost stays a flat cost"),
            HudFullFormula(&Content,FName(TEXT("build_heavy")),L1,1).FlatCosts.Contains(FString(TEXT("劲耗 +10"))));
    }
    // Formula runs: each attribute with its share and current value in its own ink.
    {
        const TArray<LDHUD::FCardRun> Runs=LDHUD::FormulaRuns(TEXT("伤害 50 = 20 + 30% 攻击力 (100) + 25% 技能强度 (100) · 4% × 最大生命 (1000)"));
        const auto Has=[&Runs](const TCHAR* Text,LDHUD::ECardInk Ink)
        {return Runs.ContainsByPredicate([Text,Ink](const LDHUD::FCardRun& Run){return Run.Text==Text&&Run.Ink==Ink;});};
        TestTrue(TEXT("Attack share in attack ink"),Has(TEXT("30% 攻击力 (100)"),LDHUD::ECardInk::AttackDamage));
        TestTrue(TEXT("Power share in power ink"),Has(TEXT("25% 技能强度 (100)"),LDHUD::ECardInk::AbilityPower));
        TestTrue(TEXT("Health share in health ink"),Has(TEXT("4% × 最大生命 (1000)"),LDHUD::ECardInk::Health));
        FString Joined;for(const LDHUD::FCardRun& Run:Runs){Joined+=Run.Text;}
        TestEqual(TEXT("The runs keep the whole line"),Joined,FString(TEXT("伤害 50 = 20 + 30% 攻击力 (100) + 25% 技能强度 (100) · 4% × 最大生命 (1000)")));
    }
    // The skill-bar popup's rich-text formula: the same runs as tagged markup, plain text escaped.
    TestEqualSensitive(TEXT("Formula markup tags each attribute run"),LDHUD::FormulaMarkup(TEXT("伤害 = 30% 攻击力 (100) < 4% × 最大生命 (1000)")),
        FString(TEXT("伤害 = <ad>30% 攻击力 (100)</> &lt; <hp>4% × 最大生命 (1000)</>")));
    return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FLDHUDCardFacesTest,"Lockdown.Rules.HUDCardFaces",EAutomationTestFlags::EditorContext|EAutomationTestFlags::EngineFilter)
bool FLDHUDCardFacesTest::RunTest(const FString& Parameters)
{
    // #198 rendered faces over the approved catalog: every active and component card at levels 1 and 10 with the bare build's
    // stats, and every stat row (as many as the catalog has), names its entry, reads every placeholder as a number, has an
    // icon and never shows spray/guard wording,
    // an unknown effect or a missing-content line.
    TSharedPtr<const FLDDemoContentSnapshot> Catalog;
    if(!LDTestApprovedFixture::Read(*this,Catalog)){return false;}
    const FLDDemoContentDefinitions& Content=Catalog->Get();
    LDTestApprovedDisplay::FScopedTable Table;if(!Table.RegisterApproved(*this,Content)){return false;}
    const FLDAttributeProjectionResult Base=LDAttributeProjection::Project(FLDAttributeBuildValues(1,{}),*Catalog);
    if(!TestTrue(TEXT("The bare level-1 build projects"),Base.IsSuccess())){return false;}
    LDHUD::FCardStats L1;L1.ADP2=Base.Value->Final.ADP2;L1.APP2=Base.Value->Final.APP2;L1.MaxHPP2=Base.Value->Final.MaxHPP2;L1.ResistP2=Base.Value->Final.ResistP2;
    LDHUD::FCardStats L10=L1;L10.Level=10;
    LDHUD::FCardStats Blueprint=L10;Blueprint.bShowScalingFormula=true;
    LDHUD::FCardStats L16=L1;L16.Level=16;
    const FLDDemoAbilityDefinition* Locked=nullptr;
    FString LookupError;
    if(!TestTrue(TEXT("Locked Q is available"),Catalog->FindAbility(TEXT("craft_q_targeted"),Locked,LookupError)&&Locked)){return false;}
    TestTrue(TEXT("The L16 active card shows the same rounded blank as combat"),
        LDHUD::ActiveCard(TEXT("craft_q_targeted"),&Content,L16).SentencePlain.Contains(LDHUD::DamageText(30562)));
    const auto WithBlaze=LDHUD::CraftTerms(Content,*Locked,16,{FName(TEXT("build_blaze"))});
    const auto NonAttack=LDHUD::CraftTerms(Content,*Locked,16,{FName(TEXT("build_blaze"))},true);
    // 白板五维线性共鸣: the blank's own AP share becomes its five-stat term (no points and no power here: nothing), the card's stays.
    TestTrue(TEXT("Preview adds blaze at generic growth to the stronger blank and keeps the card's AP term"),
        WithBlaze.bValid&&!WithBlaze.Values.Effects.IsEmpty()&&WithBlaze.Values.Effects[0].BaseP2==30562+9750
        &&WithBlaze.Values.Effects[0].APRatioBp==10500-7500);
    TestTrue(TEXT("Non-attack removes both direct damage contributions"),
        NonAttack.bValid&&!NonAttack.Values.Effects.IsEmpty()&&NonAttack.Values.Effects[0].BaseP2==0
        &&NonAttack.Values.Effects[0].APRatioBp==0);
    const auto Bad=[](const FString& Text){return Text.IsEmpty()||Text.Contains(TEXT("喷漆"))||Text.Contains(TEXT("守护"))||Text.Contains(TEXT("未知"))
        ||Text.Contains(TEXT("?"))||Text.Contains(TEXT("内容目录中找不到"))||Text.Contains(TEXT("同步中"));};
    TestTrue(TEXT("The approved catalog has actives, stats and cards"),
        !Content.Abilities.IsEmpty()&&!Content.Stats.IsEmpty()&&!Content.Cards.IsEmpty());
    int32 ActiveFaces=0,StatFaces=0,CardFaces=0;
    for(const FLDDemoAbilityDefinition& Ability:Content.Abilities)
    {
        ++ActiveFaces;
        for(const LDHUD::FCardStats& Stats:{L1,L10})
        {
            const FString At=FString::Printf(TEXT("%s L%d"),*Ability.Id,int32(Stats.Level));
            const LDHUD::FActiveCardView Card=LDHUD::ActiveCard(FName(*Ability.Id),&Content,Stats);
            TestTrue(At+TEXT(": the card reads every placeholder as a number"),Card.bKnown);
            TestFalse(At+TEXT(": name ")+Card.Name,Bad(Card.Name)||Card.Name==Ability.Id);
            TestFalse(At+TEXT(": sentence ")+Card.SentencePlain,Bad(Card.SentencePlain));
            TestFalse(At+TEXT(": target ")+Card.Target,Bad(Card.Target));
            TestFalse(At+TEXT(": cost ")+Card.Cost,Bad(Card.Cost));
            for(const FString& Line:Card.Keywords){TestFalse(At+TEXT(": keyword ")+Line,Bad(Line));}
            TestFalse(At+TEXT(": the card has an icon"),Card.IconId.IsEmpty());
        }
        const LDHUD::FActiveCardView BlueprintCard=LDHUD::ActiveCard(FName(*Ability.Id),&Content,Blueprint);
        TestTrue(Ability.Id+TEXT(": the blueprint resolves every active placeholder"),
            BlueprintCard.bKnown&&!BlueprintCard.SentencePlain.Contains(TEXT("["))&&!BlueprintCard.SentencePlain.Contains(TEXT("]")));
    }
    for(const FLDDemoStatDefinition& Stat:Content.Stats)
    {
        ++StatFaces;
        const LDHUD::FStatRowView Row=LDHUD::StatRow(Stat,2,&Content);
        TestTrue(Stat.Id+TEXT(": the row reads every per-point placeholder as a number"),Row.bKnown&&Row.Points==2);
        TestFalse(Stat.Id+TEXT(": name ")+Row.Name,Bad(Row.Name)||Row.Name==Stat.Id);
        TestFalse(Stat.Id+TEXT(": per point ")+Row.PerPoint,Bad(Row.PerPoint));
        TestFalse(Stat.Id+TEXT(": the row has an icon"),Row.IconId.IsEmpty());
    }
    for(const FLDDemoCardDefinition& Row:Content.Cards)
    {
        ++CardFaces;
        for(const LDHUD::FCardStats& Stats:{L1,L10})
        {
            const FString At=FString::Printf(TEXT("%s L%d"),*Row.Id,int32(Stats.Level));
            const LDHUD::FCardFaceView Card=LDHUD::CardFace(FName(*Row.Id),&Content,Stats);
            TestTrue(At+TEXT(": the card reads every placeholder as a number"),Card.bKnown);
            TestFalse(At+TEXT(": name ")+Card.Name,Bad(Card.Name)||Card.Name==Row.Id);
            TestFalse(At+TEXT(": sentence ")+Card.SentencePlain,Bad(Card.SentencePlain));
            for(const FString& Line:Card.Keywords){TestFalse(At+TEXT(": keyword ")+Line,Bad(Line));}
            TestFalse(At+TEXT(": the card has an icon"),Card.IconId.IsEmpty());
        }
        const LDHUD::FCardFaceView BlueprintCard=LDHUD::CardFace(FName(*Row.Id),&Content,Blueprint);
        TestTrue(Row.Id+TEXT(": the blueprint resolves every card placeholder"),
            BlueprintCard.bKnown&&!BlueprintCard.SentencePlain.Contains(TEXT("["))&&!BlueprintCard.SentencePlain.Contains(TEXT("]")));
        // P3-D: the face carries its display row's foot and supplementary line verbatim (empty without them), and its level-1
        // sentence keeps to the ≤20-character face (two lines at 100% text) and its foot to ≤9 characters (one line).
        const FLDDemoDisplayDefinition* CardDisplay=Content.FindDisplay(Row.Id);
        const LDHUD::FCardFaceView ShortFace=LDHUD::CardFace(FName(*Row.Id),&Content,L1);
        TestTrue(Row.Id+TEXT(": the face carries the display row's foot and detail"),
            CardDisplay&&ShortFace.Foot==CardDisplay->FootText&&ShortFace.Detail==CardDisplay->DetailText);
        TestTrue(FString::Printf(TEXT("%s: the face sentence keeps to 20 characters (%d): %s"),*Row.Id,ShortFace.SentencePlain.Len(),*ShortFace.SentencePlain),
            ShortFace.SentencePlain.Len()<=20);
        TestTrue(FString::Printf(TEXT("%s: the foot keeps to 9 characters (%d): %s"),*Row.Id,ShortFace.Foot.Len(),*ShortFace.Foot),ShortFace.Foot.Len()<=9);
    }
    {
        // P3-D: the element cards' repeated body tail is a short foot, said once; an edge case lives in the detail; a plain card
        // has neither.
        const LDHUD::FCardFaceView Blaze=LDHUD::CardFace(TEXT("build_blaze"),&Content,L1);
        TestTrue(TEXT("An element card's foot alone says what it does on the body: ")+Blaze.Foot+TEXT(" | ")+Blaze.Detail,
            Blaze.Foot.Contains(TEXT("本体"))&&Blaze.Foot.Contains(TEXT("第二拳"))&&Blaze.Detail.IsEmpty()&&!Blaze.SentencePlain.Contains(TEXT("本体")));
        const LDHUD::FCardFaceView Encore=LDHUD::CardFace(TEXT("card_encore"),&Content,L1);
        TestTrue(TEXT("A card's edge case moves to its detail: ")+Encore.Detail,
            Encore.Foot.IsEmpty()&&Encore.Detail.Contains(TEXT("不回劲"))&&!Encore.SentencePlain.Contains(TEXT("不回劲")));
        const LDHUD::FCardFaceView Breath=LDHUD::CardFace(TEXT("card_third_breath"),&Content,L1);
        TestTrue(TEXT("A card without supplementary text shows none"),Breath.bKnown&&Breath.Foot.IsEmpty()&&Breath.Detail.IsEmpty());
    }
    TestTrue(TEXT("Every active, stat and card of the approved catalog has its face checked"),
        ActiveFaces==Content.Abilities.Num()&&StatFaces==Content.Stats.Num()&&CardFaces==Content.Cards.Num());
    if(!FSlateApplication::IsInitialized()||Content.Abilities.IsEmpty())
    {AddError(TEXT("Summary faces require Slate and an approved active."));return false;}
    FLDResultBuild Summary;Summary.bAvailable=true;Summary.CatalogRoot=Content.Identity.Root.ToHex();
    Summary.Actives.Add({FName(*Content.Abilities[0].Id),0});
    const FLDDemoCardDefinition* SkillSelectingBody=Content.Cards.FindByPredicate([](const FLDDemoCardDefinition& Card)
    {return Card.Id==TEXT("card_fist_skill")&&Card.Form==ELDCardForm::Body;});
    if(!TestNotNull(TEXT("The result board can resolve the skill-selecting body card"),SkillSelectingBody)){return false;}
    for(const FLDDemoCardDefinition& Row:Content.Cards)
    {
        if(Row.Form==ELDCardForm::Body&&Row.Id!=SkillSelectingBody->Id&&Summary.Cards.Num()<6)
        {Summary.Cards.Add({FName(*Row.Id),ELDResultBuildTarget::Body,NAME_None,ELDDemoElement::None});}
    }
    Summary.Cards.Add({FName(*SkillSelectingBody->Id),ELDResultBuildTarget::BodySkill,
        Summary.Actives[0].DefinitionId,ELDDemoElement::None});
    if(!TestEqual(TEXT("The summary fixture has seven approved body cards"),Summary.Cards.Num(),7)){return false;}
    for(const FVector2D Size:{FVector2D(520,90),FVector2D(218,66),FVector2D(760,184)})
    {
        UWidgetTree* Tree=NewObject<UWidgetTree>();
        UWidget* Board=LDResultBuild::Make(Tree,Summary,&Content,Size.X,Size.Y,1.25f);
        Tree->RootWidget=Board;
        TArray<UWidget*> Widgets;Tree->GetAllWidgets(Widgets);
        TArray<FVector2D> PaintedSizes;
        int32 Textures=0;
        for(UWidget* Widget:Widgets)
        {
            if(auto* Face=Cast<ULDPaintLayer>(Widget))
            {
                auto Original=MoveTemp(Face->Painter);
                Face->Painter=[&PaintedSizes,Original=MoveTemp(Original)](const LDUIPaint::FContext& Paint)
                {PaintedSizes.Add(FVector2D(Paint.Geometry.GetLocalSize()));Original(Paint);};
            }
            if(const auto* Image=Cast<UImage>(Widget)){Textures+=Cast<UTexture2D>(Image->GetBrush().GetResourceObject())!=nullptr;}
        }
        const TSharedRef<SWidget> Slate=Board->TakeWidget();Slate->SlatePrepass(1.f);
        FHittestGrid HitTest;FSlateWindowElementList Draw{TSharedPtr<SWindow>()};
        Slate->Paint(FPaintArgs(nullptr,HitTest,FVector2D::ZeroVector,0.,0.f),FGeometry::MakeRoot(Size,FSlateLayoutTransform()),
            FSlateRect(0,0,Size.X,Size.Y),Draw,0,FWidgetStyle(),true);
        for(UWidget* Widget:Widgets){if(auto* Face=Cast<ULDPaintLayer>(Widget)){Face->Painter=nullptr;}}
        const FString At=FString::Printf(TEXT("Frozen summary %.0fx%.0f"),Size.X,Size.Y);
        TestTrue(At+TEXT(": approved active, dash and card textures are retained"),Textures>=3);
        TestTrue(At+TEXT(": skill and card faces are painted"),PaintedSizes.Num()>=5);
        for(const FVector2D Painted:PaintedSizes)
        {TestTrue(At+TEXT(": every painted icon receives usable geometry ")+Painted.ToString(),Painted.X>=4.&&Painted.Y>=4.);}
        if(Size.Y>=180)
        {
            for(const FVector2D Painted:PaintedSizes)
            {TestTrue(At+TEXT(": result icons remain at least 36 physical pixels at 720p"),FMath::Min(Painted.X,Painted.Y)*2./3.>=36.);}
            int32 Overflow=0;
            for(UWidget* Widget:Widgets)
            {
                if(const auto* Text=Cast<UTextBlock>(Widget))
                {Overflow+=Text->GetText().ToString()==FString::Printf(TEXT("+%d"),Summary.Cards.Num()-3);}
            }
            TestEqual(At+TEXT(": a dense column exposes its omitted card count"),Overflow,1);
        }
    }
    return true;
}
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FLDHUDSelfIconsTest,"Lockdown.Rules.HUDSelfIcons",EAutomationTestFlags::EditorContext|EAutomationTestFlags::EngineFilter)
bool FLDHUDSelfIconsTest::RunTest(const FString& Parameters)
{
    TestEqualSensitive(TEXT("A Latin name's icon is its upper-cased first letter"),LDHUD::IconGlyph(TEXT(" bolt")),FString(TEXT("B")));
    TestEqualSensitive(TEXT("A Chinese name's icon is its first character"),LDHUD::IconGlyph(TEXT("眩晕")),FString(TEXT("眩")));
    TestEqualSensitive(TEXT("An empty name is never a blank square"),LDHUD::IconGlyph(TEXT("  ")),FString(TEXT("?")));
    // More temporary statuses and recoveries than one strip row: every one shows, control statuses first.
    LDTestApprovedDisplay::FScopedTable FixtureNames;if(!FixtureNames.RegisterFixture(*this,HudFixtureTable,HudFixtureIds,HudFixtureNames)){return false;}
    const FLDDemoContentDefinitions Content=HudFixtureContent();
    FLDCombatOwnerView Combat;
    FLDCombatStatusView Root;Root.StatusId=uint8(ELDDemoStatusId::Root);Root.ExpiresAtMs=5000;Root.ControlBlocks=uint8(ELDCombatControlBlock::Move);
    FLDCombatStatusView Shield;Shield.StatusId=uint8(ELDDemoStatusId::Shield);Shield.ExpiresAtMs=4000;Shield.AmountP2=5000;
    Combat.Statuses={Shield,Root};
    while(Combat.Statuses.Num()<14){Combat.Statuses.Add(Shield);}
    Combat.bOutOfCombatRegenActive=true;
    const LDHUD::FSelfIconsView Full=LDHUD::SelfIcons(&Combat,true,0,&Content);
    TestEqual(TEXT("The strip has no cap: 14 statuses and a recovery all show"),Full.Items.Num(),15);
    TestTrue(TEXT("Control statuses come first, the recovery last"),Full.Items[0].Kind==LDHUD::ESelfIconKind::Control
        &&Full.Items.Last().Source==LDHUD::ESelfIconSource::OutOfCombatRegen);
    TestTrue(TEXT("Without the own projection the grid is syncing"),LDHUD::SelfIcons(nullptr,true,0,&Content).bSyncing);
    // The hover popup names the square and its kind; the description comes from the content catalog.
    const LDHUD::FActionDetailView RootDetail=LDHUD::SelfIconDetail(Full.Items[0],nullptr);
    TestTrue(TEXT("A control status popup heads with its line, kind and tone"),RootDetail.Name==Full.Items[0].Tip&&RootDetail.Summary.IsEmpty());
    // Status tone: what helps the bearer is positive, every control and affliction negative, an unknown id negative.
    for(const ELDDemoStatusId Id:{ELDDemoStatusId::Shield,ELDDemoStatusId::StatBoost,ELDDemoStatusId::Empowered,ELDDemoStatusId::RespawnProtection,ELDDemoStatusId::CampReturning})
    {TestTrue(FString::Printf(TEXT("Status %d is positive"),int32(Id)),LDHUD::StatusIsPositive(uint8(Id)));}
    for(const ELDDemoStatusId Id:{ELDDemoStatusId::Root,ELDDemoStatusId::Slow,ELDDemoStatusId::Exposed,ELDDemoStatusId::Taunt,ELDDemoStatusId::Disarm,
        ELDDemoStatusId::Stun,ELDDemoStatusId::Knockback,ELDDemoStatusId::Silence,ELDDemoStatusId::Burn})
    {TestFalse(FString::Printf(TEXT("Status %d is negative"),int32(Id)),LDHUD::StatusIsPositive(uint8(Id)));}
    TestFalse(TEXT("An unknown status reads as negative"),LDHUD::StatusIsPositive(200));
    TestTrue(TEXT("A shield square is positive"),Full.Items[1].bPositive&&!Full.Items[0].bPositive);
    TestTrue(TEXT("A shield popup has no kind line"),LDHUD::SelfIconDetail(Full.Items[1],nullptr).Summary.IsEmpty());
    // Remaining-time rings: the first sight of an end instant is the full ring.
    LDHUD::FStatusRings Rings;const FName Key(TEXT("Status.1"));
    TestEqual(TEXT("A newly seen status starts with a full ring"),Rings.Fraction(Key,4000,1000),1.f);
    TestEqual(TEXT("Half the span left is half a ring"),Rings.Fraction(Key,4000,2500),.5f);
    TestEqual(TEXT("A refresh (a later end) restarts the ring full"),Rings.Fraction(Key,8000,2500),1.f);
    TestEqual(TEXT("An earlier end keeps the span and shortens the ring"),Rings.Fraction(Key,5250,2500),.5f);
    TestEqual(TEXT("A passed end is an empty ring"),Rings.Fraction(Key,5250,9000),0.f);
    Rings.Retain({});
    TestEqual(TEXT("A status gone and re-applied starts a fresh full ring"),Rings.Fraction(Key,3000,2000),1.f);
    return true;
}
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FLDHUDCombatOwnerViewTest,"Lockdown.Rules.HUDCombatOwnerView",EAutomationTestFlags::EditorContext|EAutomationTestFlags::EngineFilter)
bool FLDHUDCombatOwnerViewTest::RunTest(const FString& Parameters)
{
    LDTestApprovedDisplay::FScopedTable FixtureNames;if(!FixtureNames.RegisterFixture(*this,HudFixtureTable,HudFixtureIds,HudFixtureNames)){return false;}
    FLDDemoContentDefinitions Content=HudFixtureContent();
    FLDCombatOwnerView Combat;
    FLDCombatStatusView Root;Root.StatusId=uint8(ELDDemoStatusId::Root);Root.ExpiresAtMs=11201;Root.ControlBlocks=uint8(ELDCombatControlBlock::Move);
    FLDCombatStatusView Aura;Aura.StatusId=uint8(ELDDemoStatusId::Shield);Aura.bIsPassive=true;
    FLDCombatStatusView Protection;Protection.StatusId=uint8(ELDDemoStatusId::RespawnProtection);Protection.ExpiresAtMs=20000;
    FLDCombatStatusView Shield;Shield.StatusId=uint8(ELDDemoStatusId::Shield);Shield.AmountP2=8050;Shield.ExpiresAtMs=12000;
    // The shield is listed before the root: the grid still puts the control status first.
    Combat.Statuses={Shield,Aura,Protection,Root};
    auto Tips=[](const LDHUD::FSelfIconsView& View){TArray<FString> Out;for(const LDHUD::FSelfIconView& Icon:View.Items){Out.Add(Icon.Tip);}return FString::Join(Out,TEXT(" | "));};
    LDHUD::FSelfIconsView Icons=LDHUD::SelfIcons(&Combat,true,10000,&Content);
    TestEqualSensitive(TEXT("Control first; time and shield round up; passive auras and protection stay off the grid"),
        Tips(Icons),HudName(TEXT("root"))+TEXT(" 1.3 秒 | ")+HudName(TEXT("shield"))+TEXT(" 81 2.0 秒"));
    TestTrue(TEXT("Timed statuses carry their end instant and kind"),Icons.Items.Num()==2&&Icons.Items[0].Kind==LDHUD::ESelfIconKind::Control
        &&Icons.Items[0].ExpiresAtMs==11201&&Icons.Items[1].Kind==LDHUD::ESelfIconKind::Temporary&&Icons.Items[1].ExpiresAtMs==12000&&!Icons.bSyncing);
    TestTrue(TEXT("The root square is negative and the shield square positive"),!Icons.Items[0].bPositive&&Icons.Items[1].bPositive
        &&LDHUD::SelfIconDetail(Icons.Items[1],nullptr).Summary.IsEmpty());
    TestEqualSensitive(TEXT("The missing-icon stand-in is the name's first character"),Icons.Items[0].Glyph,LDHUD::IconGlyph(HudName(TEXT("root"))));
    TestTrue(TEXT("Status squares draw their status's display icon"),Icons.Items[0].IconId==TEXT("icon_root")&&Icons.Items[1].IconId==TEXT("icon_shield"));
    TestEqualSensitive(TEXT("Without the matching authority clock no remainder is shown"),Tips(LDHUD::SelfIcons(&Combat,false,0,&Content)),
        HudName(TEXT("root"))+TEXT(" | ")+HudName(TEXT("shield"))+TEXT(" 81"));
    const LDHUD::FSelfIconsView Missing=LDHUD::SelfIcons(nullptr,true,0,&Content);
    TestTrue(TEXT("A missing projection reads as syncing, never as none"),Missing.bSyncing&&Missing.Items.IsEmpty());
    Combat.Statuses.Reset();
    Combat.bOutOfCombatRegenActive=true;
    Icons=LDHUD::SelfIcons(&Combat,true,10000,&Content);
    TestEqualSensitive(TEXT("Active out-of-combat recovery shows"),Tips(Icons),LDTerms::OutOfCombatRegen);
    TestTrue(TEXT("Recovery is a positive, untimed temporary square"),
        Icons.Items.Num()==1&&Icons.Items[0].Kind==LDHUD::ESelfIconKind::Temporary&&Icons.Items[0].ExpiresAtMs==0
        &&Icons.Items[0].IconId==LDUIIcons::OutOfCombatRegen&&Icons.Items[0].bPositive);
    Content.Parameters.OutOfCombatRegenDelayMs=5000;Content.Parameters.OutOfCombatMaxHPRegenBp=150;
    const LDHUD::FActionDetailView Slow=LDHUD::SelfIconDetail(Icons.Items[0],&Content);
    TestTrue(TEXT("The out-of-combat popup states the REGEN delay and share"),Slow.Name==LDTerms::OutOfCombatRegen
        &&Slow.Body==TEXT("脱战 5 秒后，每秒恢复 1.5% 生命上限\n出手或挨打即停"));
    Combat.bOutOfCombatRegenActive=false;
    Icons=LDHUD::SelfIcons(&Combat,true,10000,&Content);
    TestTrue(TEXT("A known projection without statuses or recoveries shows an empty strip"),Icons.Items.IsEmpty()&&!Icons.bSyncing);
    FLDCombatActionReceipt Receipt;Receipt.Origin=ELDCombatRequestOrigin::Direct;Receipt.Entry=ELDCombatEntry::W;
    Receipt.Phase=ELDCombatPhase::Rejected;Receipt.Reject=ELDCombatReject::Cooldown;Receipt.bProtectionRemoved=true;
    TestEqualSensitive(TEXT("A failed own request and the lost protection are separate facts"),LDHUD::CombatReceiptNotice(Receipt),TEXT("W：冷却中 · ")+LDTerms::ProtectionRemoved());
    Receipt.bProtectionRemoved=false;Receipt.Reject=ELDCombatReject::Cancelled;
    TestTrue(TEXT("A cancel tells nothing"),LDHUD::CombatReceiptNotice(Receipt).IsEmpty());
    Receipt.Origin=ELDCombatRequestOrigin::Nav;Receipt.Reject=ELDCombatReject::OutOfRange;
    TestTrue(TEXT("Navigation-issued attacks report through their order, not as an action failure"),LDHUD::CombatReceiptNotice(Receipt).IsEmpty());
    Receipt.Phase=ELDCombatPhase::Accepted;Receipt.Reject=ELDCombatReject::None;Receipt.bProtectionRemoved=true;
    TestEqualSensitive(TEXT("An accepted attack still reports the lost protection"),LDHUD::CombatReceiptNotice(Receipt),LDTerms::ProtectionRemoved());
    return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FLDHUDSelfIconSourceTest,"Lockdown.Rules.HUDSelfIconSource",EAutomationTestFlags::EditorContext|EAutomationTestFlags::EngineFilter)
bool FLDHUDSelfIconSourceTest::RunTest(const FString& Parameters)
{
    // ST-03: a status another contender applied names it in the popup by its roster seat; self, camps and unknown seats do not.
    FLDLobbyView Lobby;
    for(const TCHAR* Each:{TEXT("玩家甲"),TEXT("玩家乙")}){FLDLobbyMember& Member=Lobby.Members.AddDefaulted_GetRef();Member.ContenderId=FGuid::NewGuid();Member.Name=Each;}
    FLDCombatOwnerView Combat;
    FLDCombatStatusView Root;Root.StatusId=uint8(ELDDemoStatusId::Root);Root.ControlBlocks=uint8(ELDCombatControlBlock::Move);Root.SourceContender=Lobby.Members[1].ContenderId;
    FLDCombatStatusView Shield;Shield.StatusId=uint8(ELDDemoStatusId::Shield);Shield.AmountP2=100;
    FLDCombatStatusView Juggled;Juggled.StatusId=uint8(ELDDemoStatusId::Juggled);Juggled.SourceContender=FGuid::NewGuid();
    FLDCombatStatusView Resist;Resist.StatusId=uint8(ELDDemoStatusId::PushResist);
    Combat.Statuses={Root,Shield,Juggled,Resist};
    const LDHUD::FSelfIconsView Named=LDHUD::SelfIcons(&Combat,false,0,nullptr,&Lobby);
    if(!TestEqual(TEXT("Every row is a square"),Named.Items.Num(),4)){return true;}
    TestTrue(TEXT("The applier's seat names it"),Named.Items[0].SourceSeat==1&&Named.Items[0].SourceName==TEXT("玩家乙")
        &&LDHUD::SelfIconDetail(Named.Items[0],nullptr).Body.Contains(TEXT("来自 玩家乙")));
    TestTrue(TEXT("Self and camp rows and a seat the lobby does not list name nobody"),
        Named.Items[1].SourceName.IsEmpty()&&Named.Items[2].SourceName.IsEmpty()&&Named.Items[2].SourceSeat==INDEX_NONE
        &&!LDHUD::SelfIconDetail(Named.Items[1],nullptr).Body.Contains(TEXT("来自")));
    TestTrue(TEXT("Without the lobby no name is shown"),LDHUD::SelfIcons(&Combat,false,0,nullptr).Items[0].SourceName.IsEmpty());
    {
        // 连体婴: the tied status names the other end of the rope, with its seconds left.
        FLDCombatOwnerView Tied;
        FLDCombatStatusView Rope;Rope.StatusId=uint8(ELDDemoStatusId::Tethered);Rope.ExpiresAtMs=9000;Rope.SourceContender=Lobby.Members[1].ContenderId;
        Tied.Statuses={Rope};
        const LDHUD::FSelfIconsView Ends=LDHUD::SelfIcons(&Tied,true,4200,nullptr,&Lobby);
        TestTrue(TEXT("The tied badge is timed, harmful and names the partner on hover"),Ends.Items.Num()==1&&Ends.Items[0].ExpiresAtMs==9000
            &&!Ends.Items[0].bPositive&&Ends.Items[0].SourceName==TEXT("玩家乙")
            &&LDHUD::SelfIconDetail(Ends.Items[0],nullptr).Body.Contains(TEXT("和 玩家乙 拴在一起"))
            &&!LDHUD::SelfIconDetail(Ends.Items[0],nullptr).Body.Contains(TEXT("来自"))
            &&LDHUD::StatusSeconds(Ends.Items[0].ExpiresAtMs,4200)==TEXT("5"));
    }
    // A human ahead of the applier leaves (the lobby drops the member): the name still follows the applier, not a slot.
    FLDLobbyView Left=Lobby;Left.Members.RemoveAt(0);
    const LDHUD::FSelfIconsView After=LDHUD::SelfIcons(&Combat,false,0,nullptr,&Left);
    TestTrue(TEXT("A leaver does not shift the name"),After.Items[0].SourceName==TEXT("玩家乙")&&After.Items[0].SourceSeat==0);
    TestTrue(TEXT("The new windows describe their own status and tone"),Named.Items[2].ContentId==TEXT("juggled")&&!Named.Items[2].bPositive
        &&Named.Items[3].ContentId==TEXT("push_resist")&&Named.Items[3].bPositive);
    TestTrue(TEXT("Guards and stances help, juggle and shatter hurt"),LDHUD::StatusIsPositive(uint8(ELDDemoStatusId::ControlGuarded))
        &&LDHUD::StatusIsPositive(uint8(ELDDemoStatusId::FlopReady))&&LDHUD::StatusIsPositive(uint8(ELDDemoStatusId::LockFree))
        &&!LDHUD::StatusIsPositive(uint8(ELDDemoStatusId::Shattered)));
    return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FLDHUDSelfIconsNoticeTest,"Lockdown.Rules.HUDSelfIconsNotice",EAutomationTestFlags::EditorContext|EAutomationTestFlags::EngineFilter)
bool FLDHUDSelfIconsNoticeTest::RunTest(const FString& Parameters)
{
    FLDDemoContentDefinitions Content;
    const LDHUD::FSelfIconsView Missing=LDHUD::SelfIcons(nullptr,true,0,&Content);
    TestEqualSensitive(TEXT("A missing own projection shows the syncing line over the own bars"),LDHUD::SelfIconsNotice(Missing,true),FString(TEXT("状态同步中")));
    TestTrue(TEXT("The syncing line hides with the band"),LDHUD::SelfIconsNotice(Missing,false).IsEmpty());
    FLDCombatOwnerView Combat;
    TestTrue(TEXT("A known projection without statuses shows nothing, not syncing"),LDHUD::SelfIconsNotice(LDHUD::SelfIcons(&Combat,true,0,&Content),true).IsEmpty());
    return true;
}
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FLDHUDBasicAttackTermTest,"Lockdown.Rules.HUDBasicAttackTerm",EAutomationTestFlags::EditorContext|EAutomationTestFlags::EngineFilter)
bool FLDHUDBasicAttackTermTest::RunTest(const FString& Parameters)
{
    // APP_SPEC 1.2 (#148): the player reads the basic attack by its generic glossary term; retired memes never return in system text.
    const FString NotReady=LDHUD::CombatRejectText(ELDCombatReject::AttackNotReady);
    TestTrue(TEXT("The attack-not-ready reason names the basic attack by its player term"),
        NotReady.Contains(LDTerms::BasicAttack,ESearchCase::CaseSensitive));
    FLDDemoEffectDefinition Lifesteal;Lifesteal.Opcode=uint8(ELDDemoEffectOp::Lifesteal);Lifesteal.MaxHPRatioBp=450;Lifesteal.SecondaryRatioBp=5000;
    TestEqualSensitive(TEXT("The lifesteal line names the basic attack by its player term"),LDHUD::EffectLine(Lifesteal),FString(LDTerms::BasicAttack)
        +TEXT("第三拳命中回复自身")+LDTerms::MaxHealth()+TEXT("的 4.5%（打野怪 ×50%，不吃暴击）"));
    TestEqualSensitive(TEXT("The basic entry label uses the player term"),LDHUD::EntryLabel(ELDCombatEntry::Basic),FString(LDTerms::BasicAttack));
    const TCHAR* const Retired[]={TEXT("大比兜"),TEXT("精神状态"),TEXT("电量"),TEXT("力大砖飞"),TEXT("阴阳怪气"),TEXT("嘴硬"),TEXT("心大"),TEXT("手速"),
        TEXT("润"),TEXT("整活频率"),TEXT("物理超度"),TEXT("精神攻击"),TEXT("心理防线"),TEXT("提裤子"),TEXT("腿软"),TEXT("捂裆"),TEXT("免死金牌")};
    FString Technical;
    for(int32 Value=0;Value<=MAX_uint8;++Value)
    {
        FLDDemoEffectDefinition Effect;Effect.Opcode=uint8(Value);
        for(const FString& Line:{LDHUD::CombatRejectText(static_cast<ELDCombatReject>(Value)),LDHUD::EffectLine(Effect),LDHUD::EntryLabel(static_cast<ELDCombatEntry>(Value))})
        {for(const TCHAR* Term:Retired){if(Line.Contains(Term,ESearchCase::CaseSensitive)){Technical+=Line+TEXT(" | ");break;}}}
    }
    TestTrue(*FString::Printf(TEXT("No combat reason, effect line or entry label shows a retired meme term (found: %s)"),*Technical),Technical.IsEmpty());
    return true;
}
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FLDHUDIdentityPaletteTest,"Lockdown.Rules.HUDIdentityPalette",EAutomationTestFlags::EditorContext|EAutomationTestFlags::EngineFilter)
bool FLDHUDIdentityPaletteTest::RunTest(const FString& Parameters)
{
    // Identity colours follow the locked roster slot 0..5: a portrait shows the same tint as that contender's body.
    auto Spread=[](const FLinearColor& A,const FLinearColor& B){return FMath::Max3(FMath::Abs(A.R-B.R),FMath::Abs(A.G-B.G),FMath::Abs(A.B-B.B));};
    for(int32 Slot=0;Slot<6;++Slot)
    {
        const FLinearColor Tint=LDHUD::PaletteColor(uint8(Slot));
        TestTrue(*FString::Printf(TEXT("Roster slot %d portrait uses its body tint"),Slot),Tint==ULDHumanoidVisualComponent::ContenderTint(uint8(Slot)));
        for(int32 Other=0;Other<Slot;++Other)
        {TestTrue(*FString::Printf(TEXT("Roster slots %d and %d have distinct identity tints"),Other,Slot),Spread(Tint,LDHUD::PaletteColor(uint8(Other)))>=.1f);}
    }
    // A camp member's portrait uses its NPC clothing, never a contender's identity tint.
    for(const ELDDemoMonsterId Monster:{ELDDemoMonsterId::MonsterScavenger,ELDDemoMonsterId::MonsterGuardian})
    {
        const FLinearColor Camp=ULDHumanoidVisualComponent::MonsterTint(uint8(Monster));
        for(int32 Slot=0;Slot<6;++Slot)
        {TestTrue(*FString::Printf(TEXT("Creature %d is not drawn in roster slot %d's tint"),int32(Monster),Slot),Spread(Camp,LDHUD::PaletteColor(uint8(Slot)))>=.1f);}
    }
    return true;
}
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FLDHUDCooldownTextTest,"Lockdown.Rules.HUDCooldownText",EAutomationTestFlags::EditorContext|EAutomationTestFlags::EngineFilter)
bool FLDHUDCooldownTextTest::RunTest(const FString& Parameters)
{
    TestTrue(TEXT("A ready track draws no remainder"),LDHUD::CooldownText(0).IsEmpty()&&LDHUD::CooldownText(-250).IsEmpty());
    TestEqualSensitive(TEXT("From ten seconds the remainder reads in whole seconds"),LDHUD::CooldownText(12000),FString(TEXT("12")));
    TestEqualSensitive(TEXT("Whole seconds round up"),LDHUD::CooldownText(12001),FString(TEXT("13")));
    TestEqualSensitive(TEXT("Exactly ten seconds reads whole"),LDHUD::CooldownText(10000),FString(TEXT("10")));
    TestEqualSensitive(TEXT("A remainder that rounds up to ten seconds reads whole, never 10.0"),LDHUD::CooldownText(9950),FString(TEXT("10")));
    TestEqualSensitive(TEXT("Below ten seconds the remainder reads in tenths"),LDHUD::CooldownText(3200),FString(TEXT("3.2")));
    TestEqualSensitive(TEXT("Tenths round up"),LDHUD::CooldownText(3201),FString(TEXT("3.3")));
    TestEqualSensitive(TEXT("The last tenth below ten seconds"),LDHUD::CooldownText(9900),FString(TEXT("9.9")));
    TestEqualSensitive(TEXT("Any live remainder reads at least a tenth, never 0.0"),LDHUD::CooldownText(1),FString(TEXT("0.1")));
    LDHUD::FActionContext Context;Context.KeyLabel=TEXT("Q");Context.bOwnContext=true;Context.bPlaying=true;Context.bAlive=true;Context.bClock=true;Context.NowMs=4800;
    LDHUD::FActionInput Bolt;Bolt.Slot=LDHUD::EActionSlot::Q;Bolt.bProjected=true;Bolt.bHasSource=true;Bolt.Name=TEXT("技能甲");Bolt.ReadyAtMs=8000;Bolt.CooldownMs=8000;
    TestEqualSensitive(TEXT("The slot view carries the remainder drawn over the mask"),LDHUD::Action(Bolt,Context).Countdown,FString(TEXT("3.2")));
    Context.NowMs=8000;
    TestTrue(TEXT("The remainder disappears once the authority clock reaches the track end"),LDHUD::Action(Bolt,Context).Countdown.IsEmpty());
    Context.NowMs=4800;Context.bClock=false;
    TestTrue(TEXT("Without the authority clock no remainder is drawn"),LDHUD::Action(Bolt,Context).Countdown.IsEmpty());
    return true;
}
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FLDHUDActionStatesTest,"Lockdown.Rules.HUDActionStates",EAutomationTestFlags::EditorContext|EAutomationTestFlags::EngineFilter)
bool FLDHUDActionStatesTest::RunTest(const FString& Parameters)
{
    LDHUD::FActionContext Context;Context.KeyLabel=TEXT("Q");Context.bOwnContext=true;Context.bPlaying=true;Context.bAlive=true;Context.bClock=true;Context.NowMs=4800;Context.bMomentumKnown=true;Context.MomentumP2=10000;
    LDHUD::FActionInput Bolt;Bolt.Slot=LDHUD::EActionSlot::Q;Bolt.bProjected=true;Bolt.bHasSource=true;Bolt.Name=TEXT("技能甲");Bolt.MomentumCostP2=3050;
    LDHUD::FActionView View=LDHUD::Action(Bolt,Context);
    LDHUD::EActionLook Shown=LDHUD::ActionLook(View,false);
    TestEqualSensitive(TEXT("The cost chip shows only the momentum cost, rounded down like the shown momentum"),View.Cost,FString(TEXT("30")));
    TestTrue(TEXT("A learned active shows its name's first character as the icon"),View.Glyph==TEXT("技"));
    TestTrue(TEXT("A ready, affordable active looks ready"),Shown==LDHUD::EActionLook::Ready);
    Bolt.ReadyAtMs=8000;Bolt.CooldownMs=8000;View=LDHUD::Action(Bolt,Context);Shown=LDHUD::ActionLook(View,false);
    TestTrue(TEXT("A cooling active looks cooling and carries its remainder"),Shown==LDHUD::EActionLook::Cooling&&View.Countdown==TEXT("3.2"));
    Context.MomentumP2=1000;View=LDHUD::Action(Bolt,Context);
    TestTrue(TEXT("A cooldown outranks short momentum"),LDHUD::ActionLook(View,false)==LDHUD::EActionLook::Cooling);
    Bolt.ReadyAtMs=0;View=LDHUD::Action(Bolt,Context);Shown=LDHUD::ActionLook(View,false);
    TestTrue(TEXT("Short momentum without a cooldown has its own look and still sends"),Shown==LDHUD::EActionLook::MomentumShort&&View.State==LDTerms::MomentumShort()&&View.bCanSubmitIntent);
    Bolt.bControlled=true;View=LDHUD::Action(Bolt,Context);Shown=LDHUD::ActionLook(View,false);
    TestTrue(TEXT("A control status outranks short momentum"),Shown==LDHUD::EActionLook::Controlled);
    Bolt.ReadyAtMs=8000;View=LDHUD::Action(Bolt,Context);
    TestTrue(TEXT("A control status outranks the cooldown, whose remainder still shows"),LDHUD::ActionLook(View,false)==LDHUD::EActionLook::Controlled&&View.Countdown==TEXT("3.2"));
    Shown=LDHUD::ActionLook(View,true);
    TestTrue(TEXT("The armed entry outranks its remaining limits"),Shown==LDHUD::EActionLook::Armed);
    Bolt.bControlled=false;Bolt.ReadyAtMs=0;Context.MomentumP2=10000;
    LDHUD::FActionInput Empty;Empty.Slot=LDHUD::EActionSlot::W;Empty.bProjected=true;View=LDHUD::Action(Empty,Context);Shown=LDHUD::ActionLook(View,true);
    TestTrue(TEXT("An empty slot looks empty even when armed and has no cost or icon glyph"),Shown==LDHUD::EActionLook::Empty&&View.Cost.IsEmpty()&&View.Glyph.IsEmpty()&&View.Name.IsEmpty());
    Context.bAlive=false;View=LDHUD::Action(Bolt,Context);Shown=LDHUD::ActionLook(View,true);
    TestTrue(TEXT("A dead owner's slot is blocked, never armed"),Shown==LDHUD::EActionLook::Blocked&&View.State==LDTerms::Dead);
    Context.bAlive=true;Bolt.ServerBlock=TEXT("目标不可用");View=LDHUD::Action(Bolt,Context);Shown=LDHUD::ActionLook(View,false);
    TestTrue(TEXT("A published server reason blocks the look and its tooltip names the reason"),Shown==LDHUD::EActionLook::Blocked&&View.State==TEXT("目标不可用"));
    Bolt.ServerBlock.Reset();Bolt.MomentumCostP2=0;
    TestTrue(TEXT("An active without a cost shows no chip"),LDHUD::Action(Bolt,Context).Cost.IsEmpty());
    LDHUD::FActionInput Unprojected=Bolt;Unprojected.bProjected=false;Unprojected.MomentumCostP2=5000;View=LDHUD::Action(Unprojected,Context);
    TestTrue(TEXT("Without a projection there is no cost and the slot is unsynced"),View.Cost.IsEmpty()&&LDHUD::ActionLook(View,false)==LDHUD::EActionLook::Blocked);
    FLDCombatActionReceipt Receipt;Receipt.Origin=ELDCombatRequestOrigin::Direct;Receipt.Entry=ELDCombatEntry::W;Receipt.Phase=ELDCombatPhase::Rejected;Receipt.Reject=ELDCombatReject::OutOfRange;
    TestEqualSensitive(TEXT("The pressed slot shows the reason of the player's failed request"),LDHUD::CombatReceiptSlotNotice(Receipt),FString(TEXT("超出射程")));
    Receipt.Entry=ELDCombatEntry::Basic;
    TestTrue(TEXT("The basic attack has no slot to tell"),LDHUD::CombatReceiptSlotNotice(Receipt).IsEmpty());
    Receipt.Entry=ELDCombatEntry::Q;Receipt.Reject=ELDCombatReject::Cancelled;
    TestTrue(TEXT("A cancel tells the slot nothing"),LDHUD::CombatReceiptSlotNotice(Receipt).IsEmpty());
    Receipt.Reject=ELDCombatReject::PreInputExpired;
    TestTrue(TEXT("An expired pre-input press flashes its slot and posts a line (CB-01)"),
        LDHUD::CombatReceiptSlotNotice(Receipt)==TEXT("前一个动作未结束")&&LDHUD::CombatReceiptNotice(Receipt).Contains(TEXT("前一个动作未结束")));
    Receipt.Reject=ELDCombatReject::Cooldown;Receipt.Origin=ELDCombatRequestOrigin::Nav;
    TestTrue(TEXT("A navigation-issued request tells the slot nothing"),LDHUD::CombatReceiptSlotNotice(Receipt).IsEmpty());
    Receipt.Origin=ELDCombatRequestOrigin::Direct;Receipt.Phase=ELDCombatPhase::Accepted;
    TestTrue(TEXT("An accepted request tells the slot nothing"),LDHUD::CombatReceiptSlotNotice(Receipt).IsEmpty());
    return true;
}
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FLDHUDDeathCauseTest,"Lockdown.Rules.HUDDeathCause",EAutomationTestFlags::EditorContext|EAutomationTestFlags::EngineFilter)
bool FLDHUDDeathCauseTest::RunTest(const FString& Parameters)
{
    const FGuid Self=FGuid::NewGuid(),Rival=FGuid::NewGuid(),Other=FGuid::NewGuid();
    FLDLobbyView Lobby;
    FLDLobbyMember Me;Me.ContenderId=Self;Me.Name=TEXT("我");Lobby.Members.Add(Me);
    FLDLobbyMember Killer;Killer.ContenderId=Rival;Killer.Name=TEXT("玩家甲");Lobby.Members.Add(Killer);
    FLDKillFeedView Feed;Feed.Generation=7;
    auto AddNotice=[&Feed](uint64 Serial,const FGuid& Victim,const FGuid& By,ELDKillCause Kind,int64 AtMs)
    {FLDKillNotice Entry;Entry.Serial=Serial;Entry.Victim=Victim;Entry.Killer=By;Entry.Cause=Kind;Entry.OccurredAtMs=AtMs;Feed.Notices.Add(Entry);};
    auto CauseAt=[&Feed,&Lobby,&Self](uint32 Generation,int64 NotBeforeMs){return LDHUD::DeathCause(Feed,Generation,Self,NotBeforeMs,Lobby,LDTerms::CampLow,LDTerms::CampHigh,LDTerms::CampElite,LDTerms::Boss);};
    AddNotice(1,Self,FGuid(),ELDKillCause::CampHigh,10000);
    AddNotice(2,Other,Rival,ELDKillCause::Contender,30000);
    AddNotice(3,Self,Rival,ELDKillCause::Contender,50000);
    TestEqualSensitive(TEXT("The newest own death names its killer from the public roster"),CauseAt(7,40000),LDTerms::KilledBy(TEXT("玩家甲")));
    TestTrue(TEXT("A feed of another generation is not this match"),CauseAt(8,0).IsEmpty()&&CauseAt(0,0).IsEmpty());
    TestTrue(TEXT("Before this life's notice arrives an older death never stands in"),CauseAt(7,60000).IsEmpty());
    TestTrue(TEXT("Without an own identity there is no cause"),LDHUD::DeathCause(Feed,7,FGuid(),0,Lobby,LDTerms::CampLow,LDTerms::CampHigh,LDTerms::CampElite,LDTerms::Boss).IsEmpty());
    Feed.Notices.RemoveAt(2);
    TestEqualSensitive(TEXT("A camp death names the approved creature of its tier and why nobody got the kill reward (CB-07)"),CauseAt(7,0),
        LDTerms::KilledBy(LDTerms::CampHigh)+LDTerms::NoKillReward);
    TestTrue(TEXT("Another contender's death is never the player's cause"),CauseAt(7,20000).IsEmpty());
    AddNotice(4,Self,FGuid(),ELDKillCause::CampLow,70000);
    TestEqualSensitive(TEXT("The low camp tier has its own creature"),CauseAt(7,60000),LDTerms::KilledBy(LDTerms::CampLow)+LDTerms::NoKillReward);
    AddNotice(5,Self,FGuid::NewGuid(),ELDKillCause::Contender,80000);
    TestEqualSensitive(TEXT("A killer missing from the roster is not given an invented name"),CauseAt(7,60000),LDTerms::KilledBy(TEXT("未列名参赛者")));
    TestFalse(TEXT("A contender kill never claims the reward went to nobody"),CauseAt(7,60000).Contains(LDTerms::NoKillReward));
    AddNotice(6,Self,FGuid(),ELDKillCause::Unowned,90000);
    TestEqualSensitive(TEXT("A death without a contender owner says so and that nobody got the kill reward"),CauseAt(7,60000),
        FString(TEXT("没人拿到击杀奖励")));
    AddNotice(7,Self,FGuid(),ELDKillCause::CampMid,95000);
    TestEqualSensitive(TEXT("The Mid camp tier has its own name"),CauseAt(7,60000),LDTerms::KilledBy(LDTerms::CampMid)+LDTerms::NoKillReward);
    AddNotice(8,Self,FGuid(),ELDKillCause::CampUpper,96000);
    TestEqualSensitive(TEXT("The Upper camp tier has its own name"),CauseAt(7,60000),LDTerms::KilledBy(LDTerms::CampUpper)+LDTerms::NoKillReward);
    FLDOwnerState Own;Own.LifePhase=ELDLifePhase::Dead;Own.RespawnAtMs=12000;
    TestEqualSensitive(TEXT("The death countdown counts whole seconds to the return, no reassurance line"),LDHUD::Death(Own,true,0).Countdown,LDTerms::RespawnIn(12));
    {
        // The death view's killer line takes the name alone.
        const auto KillerAt=[&Feed,&Lobby,&Self](int64 NotBeforeMs)
        {
            FString Name;LDHUD::DeathCause(Feed,7,Self,NotBeforeMs,Lobby,LDTerms::CampLow,LDTerms::CampHigh,LDTerms::CampElite,LDTerms::Boss,nullptr,nullptr,&Name);
            return Name;
        };
        AddNotice(9,Self,Rival,ELDKillCause::Contender,97000);
        TestEqualSensitive(TEXT("A contender's kill names the killer alone"),KillerAt(96500),FString(TEXT("玩家甲")));
        AddNotice(10,Self,FGuid(),ELDKillCause::CampLow,98000);
        TestEqualSensitive(TEXT("A camp's kill names the camp's creature"),KillerAt(97500),FString(LDTerms::CampLow));
        AddNotice(11,Self,FGuid(),ELDKillCause::Unowned,99000);
        TestTrue(TEXT("A death nobody owns names nobody"),KillerAt(98500).IsEmpty());
    }
    {
        // 谁打的: the recap window's largest sources, one row per attacker and source, largest first, at most three.
        FLDLobbyMember Second;Second.ContenderId=Other;Second.Name=TEXT("玩家乙");Lobby.Members.Add(Second);
        FLDOwnerState Dead;Dead.LifePhase=ELDLifePhase::Dead;Dead.Match=7;Dead.Life=2;Dead.ContenderId=Self;
        FLDDeathRecapView Recap;Recap.Match=7;Recap.Life=2;Recap.WindowMs=10000;
        const auto Hit=[&Recap](const FGuid& By,FName Monster,ELDCombatSourceKind Kind,FName Id,int64 P2,uint8 Reaction)
        {
            FLDDamageLine& Line=Recap.Lines.AddDefaulted_GetRef();
            Line.Contender=By;Line.MonsterId=Monster;Line.Source.Kind=Kind;Line.Source.DefinitionId=Id;Line.DamageP2=P2;Line.Reaction=Reaction;
        };
        Hit(Rival,NAME_None,ELDCombatSourceKind::Basic,NAME_None,30000,0);
        Hit(Rival,NAME_None,ELDCombatSourceKind::Learned,TEXT("test_skill"),127500,0);
        Hit(Other,NAME_None,ELDCombatSourceKind::Learned,TEXT("test_skill"),19800,uint8(ELDCombatReaction::Overload));
        Hit(FGuid(),TEXT("test_camp"),ELDCombatSourceKind::Basic,TEXT("test_camp"),100,0);
        Hit(Rival,NAME_None,ELDCombatSourceKind::Basic,NAME_None,11200,0);
        const LDHUD::FDeathSourcesView Sources=LDHUD::DeathSources(Recap,Dead,Lobby,nullptr);
        if(TestTrue(TEXT("The sources of this life's recap are shown, at most three"),Sources.bAvailable&&Sources.Rows.Num()==LDHUD::DeathSourcesMax))
        {
            TestTrue(TEXT("The largest source leads with the full bar"),Sources.Rows[0].Who==TEXT("玩家甲")&&Sources.Rows[0].Amount==TEXT("1275")
                &&FMath::IsNearlyEqual(Sources.Rows[0].Share,1.f)&&!Sources.Rows[0].bBasic);
            TestTrue(TEXT("Lines of one attacker and source add up; a basic attack is marked as one"),Sources.Rows[1].Who==TEXT("玩家甲")
                &&Sources.Rows[1].What==LDTerms::BasicAttack&&Sources.Rows[1].Amount==TEXT("412")&&Sources.Rows[1].bBasic
                &&FMath::IsNearlyEqual(Sources.Rows[1].Share,412.f/1275.f));
            TestTrue(TEXT("Reaction damage reads as its reaction"),Sources.Rows[2].Who==TEXT("玩家乙")&&Sources.Rows[2].Amount==TEXT("198")
                &&Sources.Rows[2].What==LDTerms::ReactionTerm(uint8(ELDCombatReaction::Overload)));
        }
        Dead.Life=3;
        TestFalse(TEXT("Another life's recap is never shown"),LDHUD::DeathSources(Recap,Dead,Lobby,nullptr).bAvailable);
        Dead.Life=2;Recap.Lines.Reset();
        // Nobody owns it: the row is its cause alone (the reaction, the ground, the burn), never a doubled fallback.
        Hit(FGuid(),NAME_None,ELDCombatSourceKind::None,NAME_None,30000,uint8(ELDCombatReaction::Methane));
        Hit(FGuid(),NAME_None,ELDCombatSourceKind::None,NAME_None,20000,0);Recap.Lines.Last().bBurn=true;
        Hit(FGuid(),NAME_None,ELDCombatSourceKind::None,NAME_None,10000,0);Recap.Lines.Last().Ground=uint8(ELDGroundStateKind::Field);
        const LDHUD::FDeathSourcesView Unowned=LDHUD::DeathSources(Recap,Dead,Lobby,nullptr);
        if(TestEqual(TEXT("Every ownerless cause gets its own row"),Unowned.Rows.Num(),3))
        {
            TestTrue(TEXT("An ownerless reaction reads as the reaction alone"),Unowned.Rows[0].Who.IsEmpty()
                &&Unowned.Rows[0].What==LDTerms::ReactionTerm(uint8(ELDCombatReaction::Methane)));
            TestTrue(TEXT("An ownerless burn reads as the burn"),Unowned.Rows[1].Who.IsEmpty()&&Unowned.Rows[1].What==LDTerms::Burn);
            TestTrue(TEXT("An ownerless ground tick reads as its ground"),Unowned.Rows[2].Who.IsEmpty()
                &&Unowned.Rows[2].What==LDTerms::GroundNames[uint8(ELDGroundStateKind::Field)]);
        }
        Recap.Lines.Reset();
        TestTrue(TEXT("A recap without damage shows no rows"),LDHUD::DeathSources(Recap,Dead,Lobby,nullptr).bAvailable
            &&LDHUD::DeathSources(Recap,Dead,Lobby,nullptr).Rows.IsEmpty());
    }
    return true;
}
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FLDHUDKillFeedSelfTest,"Lockdown.Rules.HUDKillFeedSelf",EAutomationTestFlags::EditorContext|EAutomationTestFlags::EngineFilter)
bool FLDHUDKillFeedSelfTest::RunTest(const FString& Parameters)
{
    const FGuid Self=FGuid::NewGuid(),Rival=FGuid::NewGuid(),Other=FGuid::NewGuid();
    auto Line=[](const FLDKillNotice& Source,const FGuid& Viewer,const TCHAR* VictimName,const TCHAR* KillerName)
    {return LDHUD::KillFeedLine(Source,Viewer,VictimName,KillerName,LDTerms::CampLow,LDTerms::CampHigh,LDTerms::CampElite,LDTerms::Boss);};
    FLDKillNotice Notice;Notice.Cause=ELDKillCause::Contender;Notice.Victim=Rival;Notice.Killer=Self;
    LDHUD::FKillFeedLineView Shown=Line(Notice,Self,TEXT("乙"),TEXT("我"));
    TestTrue(TEXT("The player's own kill says 你 and is highlighted"),Shown.bSelf&&Shown.Text==LDTerms::KillLine(TEXT("你"),TEXT("乙")));
    Notice.Victim=Self;Notice.Killer=Rival;Shown=Line(Notice,Self,TEXT("我"),TEXT("甲"));
    TestTrue(TEXT("The player's own death says 你 and is highlighted"),Shown.bSelf&&Shown.Text==LDTerms::KillLine(TEXT("甲"),TEXT("你")));
    Notice.Cause=ELDKillCause::CampLow;Notice.Killer.Invalidate();Shown=Line(Notice,Self,TEXT("我"),TEXT(""));
    TestTrue(TEXT("A camp death of the player says 你"),Shown.bSelf&&Shown.Text==LDTerms::KilledByLine(TEXT("你"),LDTerms::CampLow));
    Notice.Cause=ELDKillCause::Contender;Notice.Victim=Other;Notice.Killer=Rival;Shown=Line(Notice,Self,TEXT("丙"),TEXT("甲"));
    TestTrue(TEXT("Other contenders keep their roster names and are not highlighted"),!Shown.bSelf&&Shown.Text==LDTerms::KillLine(TEXT("甲"),TEXT("丙")));
    Notice.Victim=Self;
    TestFalse(TEXT("Without an own identity nothing is marked or renamed"),Line(Notice,FGuid(),TEXT("我"),TEXT("甲")).bSelf||Line(Notice,FGuid(),TEXT("我"),TEXT("甲")).Text.Contains(TEXT("你")));
    Notice.Cause=ELDKillCause::CampHigh;Notice.Victim=Other;Notice.Killer=Self;Shown=Line(Notice,Self,TEXT("丙"),TEXT("我"));
    TestTrue(TEXT("Only a contender kill can credit the player"),!Shown.bSelf&&Shown.Text==LDTerms::KilledByLine(TEXT("丙"),LDTerms::CampHigh));
    return true;
}
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FLDHUDScoreboardTest,"Lockdown.Rules.HUDScoreboard",EAutomationTestFlags::EditorContext|EAutomationTestFlags::EngineFilter)
bool FLDHUDScoreboardTest::RunTest(const FString& Parameters)
{
    const FGuid Ana=FGuid::NewGuid(),Bo=FGuid::NewGuid(),Cy=FGuid::NewGuid(),Di=FGuid::NewGuid(),Gone=FGuid::NewGuid();
    FLDLobbyView Lobby;Lobby.Generation=3;
    for(const TPair<FGuid,const TCHAR*>& Member:TArray<TPair<FGuid,const TCHAR*>>{{Ana,TEXT("阿娜")},{Bo,TEXT("阿博")},{Cy,TEXT("阿西")},{Di,TEXT("阿迪")}})
    {FLDLobbyMember& Row=Lobby.Members.AddDefaulted_GetRef();Row.ContenderId=Member.Key;Row.Name=Member.Value;}
    Lobby.Members[3].Kind=ELDContenderKind::OpponentAI;
    FLDKillFeedView Feed;Feed.Generation=3;
    Feed.Scores={{Ana,1,2,5},{Bo,3,4,0},{Cy,3,1,1},{Di,1,2,0},{Gone,0,0,0}};
    const TArray<LDHUD::FScoreLine> Lines=LDHUD::Scoreboard(Feed,3,Lobby,Ana);
    if(!TestEqual(TEXT("Every contender of the match has a row"),Lines.Num(),5)){return false;}
    TestEqual(TEXT("Most kills first; the tie goes to fewer deaths"),Lines[0].Name,FString(TEXT("阿西")));
    TestEqual(TEXT("Then the other three-kill contender"),Lines[1].Name,FString(TEXT("阿博")));
    TestEqual(TEXT("Equal kills and deaths keep roster order; the own row says so"),Lines[2].Name,FString(TEXT("阿娜")));
    TestTrue(TEXT("Only the own row is marked as the player"),Lines[2].bSelf&&!Lines[0].bSelf&&!Lines[3].bSelf);
    TestEqual(TEXT("An AI opponent is named as one"),Lines[3].Name,FString(TEXT("阿迪（AI）")));
    TestEqual(TEXT("A contender no longer in the room is shown as having left"),Lines[4].Name,FString(TEXT("（已离开）")));
    TestTrue(TEXT("The row keeps its own kills, deaths and assists"),Lines[2].Kills==1&&Lines[2].Deaths==2&&Lines[2].Assists==5);
    TestTrue(TEXT("Another match's feed shows no scoreboard"),LDHUD::Scoreboard(Feed,4,Lobby,Ana).IsEmpty());
    TestTrue(TEXT("No match shows no scoreboard"),LDHUD::Scoreboard(Feed,0,Lobby,Ana).IsEmpty());
    return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FLDHUDScoreBugTest,"Lockdown.Rules.HUDScoreBug",EAutomationTestFlags::EditorContext|EAutomationTestFlags::EngineFilter)
bool FLDHUDScoreBugTest::RunTest(const FString& Parameters)
{
    FLDPublicMatchView Public;Public.Generation=5;Public.Timeline.Generation=5;
    TestFalse(TEXT("No stage, no bug"),LDHUD::ScoreBug(Public,true,1000).bKnown);
    Public.Timeline.Stage=ELDMatchStage::Rest;Public.Timeline.RestIndex=0;Public.Timeline.StepEndsAtMs=31000;
    LDHUD::FScoreBugView Bug=LDHUD::ScoreBug(Public,true,1000);
    TestTrue(TEXT("The opening rest is the first beat with its step clock"),Bug.bKnown&&Bug.bRest&&Bug.Beat==0&&Bug.Clock==TEXT("0:30")&&!Bug.bUrgent);
    TestTrue(TEXT("Without a clock no remainder is guessed"),LDHUD::ScoreBug(Public,false,1000).Clock.IsEmpty());
    Public.Timeline.RestIndex=FLDTimelineParameters::TimedSegments;Public.Timeline.StepEndsAtMs=9000;
    Bug=LDHUD::ScoreBug(Public,true,1000);
    TestTrue(TEXT("The last rest is beat seven of eight, urgent in its last ten seconds"),Bug.Beat==6&&Bug.bUrgent&&Bug.Label==TEXT("最终休息"));
    Public.Timeline.Stage=ELDMatchStage::Field;Public.Timeline.FieldSegment=1;
    TestEqual(TEXT("The second field is the fourth beat"),LDHUD::ScoreBug(Public,false,0).Beat,3);
    Public.Timeline.Stage=ELDMatchStage::FinalField;
    Bug=LDHUD::ScoreBug(Public,true,1000);
    TestTrue(TEXT("The final field is the last beat, with no clock before the showdown starts"),Bug.Beat==LDHUD::ScoreBugBeats-1&&Bug.bFinal&&Bug.Clock.IsEmpty());
    // Seats: the lobby order, the own seat, the emblem carrier and a fresh public KO; nothing private.
    const FGuid A=FGuid::NewGuid(),B=FGuid::NewGuid();
    FLDLobbyView Lobby;
    {FLDLobbyMember Member;Member.ContenderId=A;Member.Name=TEXT("甲");Lobby.Members.Add(Member);}
    {FLDLobbyMember Member;Member.ContenderId=B;Member.Name=TEXT("乙");Lobby.Members.Add(Member);}
    TestTrue(TEXT("A seat is the roster position"),LDHUD::SeatOf(Lobby,B)==1&&LDHUD::SeatOf(Lobby,FGuid::NewGuid())==INDEX_NONE);
    {FLDEmblemView& Carried=Public.Emblems.AddDefaulted_GetRef();Carried.Serial=1;Carried.Carrier=B;}
    FLDKillFeedView Kills;Kills.Generation=5;
    FLDKillNotice Notice;Notice.Serial=1;Notice.Victim=A;Notice.Killer=B;Notice.Cause=ELDKillCause::Contender;Notice.OccurredAtMs=10000;Kills.Notices.Add(Notice);
    TArray<LDHUD::FSeatPlateView> Plates=LDHUD::SeatPlates(Lobby,Public,Kills,A,true,12000);
    TestTrue(TEXT("One plate per seat"),Plates.Num()==2&&Plates[0].Seat==0&&Plates[1].Seat==1);
    TestTrue(TEXT("The own seat and the emblem carrier are marked"),Plates[0].bSelf&&!Plates[1].bSelf&&Plates[1].bCarrier&&!Plates[0].bCarrier);
    TestTrue(TEXT("A fresh public KO strikes the victim's plate"),Plates[0].bRecentKO&&!Plates[1].bRecentKO);
    Plates=LDHUD::SeatPlates(Lobby,Public,Kills,A,true,10000+int64(LDHUD::FEventFeed::LineSeconds*1000.));
    TestFalse(TEXT("The strike leaves with the feed line"),Plates[0].bRecentKO);
    // A downed seat's public respawn instant counts down in whole seconds, rounded up (PO 2026-12-12).
    Public.Respawns.Add({B,15200});
    Plates=LDHUD::SeatPlates(Lobby,Public,Kills,A,true,12000);
    TestTrue(TEXT("A downed seat shows its respawn seconds, others none"),Plates[1].RespawnSeconds==TEXT("4")&&Plates[0].RespawnSeconds.IsEmpty());
    TestTrue(TEXT("Without a clock no respawn seconds are guessed"),LDHUD::SeatPlates(Lobby,Public,Kills,A,false,0)[1].RespawnSeconds.IsEmpty());
    TestTrue(TEXT("A passed respawn instant shows nothing"),LDHUD::SeatPlates(Lobby,Public,Kills,A,true,15200)[1].RespawnSeconds.IsEmpty());
    Public.Respawns.Reset();
    while(Lobby.Members.Num()<LDMatchLifecycle::VFXMaxContenders)
    {
        FLDLobbyMember& Dummy=Lobby.Members.AddDefaulted_GetRef();
        Dummy.ContenderId=FGuid::NewGuid();Dummy.Name=TEXT("假人");Dummy.Kind=ELDContenderKind::OpponentAI;
    }
    TestEqual(TEXT("A regular game shows eight seat plates"),LDHUD::SeatPlates(Lobby,Public,Kills,A,false,0).Num(),LDMatchLifecycle::MaxContenders);
    Plates=LDHUD::SeatPlates(Lobby,Public,Kills,A,false,0,true);
    TestTrue(TEXT("Practice keeps the ninth seat plate"),Plates.Num()==9&&Plates.Last().Seat==8&&Plates.Last().ContenderId==Lobby.Members.Last().ContenderId);
    const TMap<FGuid,LDHUD::FTacticalSighting> Sightings;
    const auto Tactical=[&](bool bPractice){return LDHUD::BuildTacticalScoreboard(Public,Kills,Lobby,A,Sightings,nullptr,nullptr,false,0,bPractice);};
    TestEqual(TEXT("An ordinary tactical roster keeps eight seats"),Tactical(false).Num(),LDMatchLifecycle::MaxContenders);
    auto Rows=Tactical(true);
    TestTrue(TEXT("Practice lists the ninth AI before scores arrive"),Rows.Num()==9&&Rows.Last().Presentation==8);
    for(const FLDLobbyMember& Member:Lobby.Members){Kills.Scores.AddDefaulted_GetRef().ContenderId=Member.ContenderId;}
    Kills.Scores.Last().Kills=1;
    Rows=Tactical(true);
    TestTrue(TEXT("The leading ninth AI keeps its roster plate when scores sort"),Rows.Num()==9&&Rows[0].Presentation==8&&Rows[0].ContenderId==Lobby.Members.Last().ContenderId);
    // A camp death names its camp; a contender kill names nobody here.
    FLDKillNotice Camp;Camp.Cause=ELDKillCause::CampHigh;
    TestEqualSensitive(TEXT("A camp death names its approved camp"),LDHUD::KillerLabel(Camp,TEXT("低"),TEXT("高"),TEXT("精"),TEXT("首")),FString(TEXT("高")));
    TestTrue(TEXT("A contender kill has no camp label"),LDHUD::KillerLabel(Notice,TEXT("低"),TEXT("高"),TEXT("精"),TEXT("首")).IsEmpty());
    TestTrue(TEXT("Element glyphs follow the element order"),LDHUD::ElementGlyph(uint8(ELDCombatElement::Water))==LDTerms::ElementWater&&LDHUD::ElementGlyph(0).IsEmpty());
    return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FLDHUDEventFeedTest,"Lockdown.Rules.HUDEventFeed",EAutomationTestFlags::EditorContext|EAutomationTestFlags::EngineFilter)
bool FLDHUDEventFeedTest::RunTest(const FString& Parameters)
{
    const FGuid Self=FGuid::NewGuid(),Rival=FGuid::NewGuid();
    FLDLobbyView Lobby;
    {FLDLobbyMember Member;Member.ContenderId=Self;Member.Name=TEXT("我");Lobby.Members.Add(Member);}
    {FLDLobbyMember Member;Member.ContenderId=Rival;Member.Name=TEXT("甲");Lobby.Members.Add(Member);}
    FLDPublicMatchView Public;Public.Generation=3;Public.Phase=ELDMatchPhase::Development;
    Public.Airdrop.Serial=1;Public.Airdrop.Phase=ELDAirdropPhase::Claimed;Public.Boss.Phase=ELDBossPhase::Pending;
    Public.Leader.Leader=Rival;
    FLDKillFeedView Kills;Kills.Generation=3;
    FLDKillNotice Old;Old.Serial=1;Old.Cause=ELDKillCause::Contender;Old.Victim=Rival;Old.Killer=Self;Old.OccurredAtMs=1000;Kills.Notices.Add(Old);
    LDHUD::FEventFeedInput In;In.Public=&Public;In.Kills=&Kills;In.Lobby=&Lobby;In.Self=Self;In.bClock=true;In.NowMs=20000;In.LocalSeconds=100;
    In.LowCampName=LDTerms::CampLow;In.HighCampName=LDTerms::CampHigh;In.EliteCampName=LDTerms::CampElite;In.BossName=LDTerms::Boss;
    LDHUD::FEventFeed Feed;
    auto Texts=[&Feed](){TArray<FString> Out;for(const LDHUD::FEventLine& Line:Feed.Lines()){Out.Add(Line.Text);}return Out;};
    Feed.Observe(In);
    TestTrue(TEXT("Joining mid-match replays neither old kills nor the state already in place"),Feed.Lines().IsEmpty());
    // A fresh kill, the flagpole opening, a new drop landing, the Boss appearing, a new leader and the final's emblem minted.
    FLDKillNotice Fresh;Fresh.Serial=2;Fresh.Cause=ELDKillCause::Contender;Fresh.Victim=Self;Fresh.Killer=Rival;Fresh.OccurredAtMs=19500;Kills.Notices.Add(Fresh);
    Public.Phase=ELDMatchPhase::CaptureOpen;Public.Airdrop.Serial=2;Public.Airdrop.Phase=ELDAirdropPhase::Landed;Public.Boss.Phase=ELDBossPhase::Alive;
    Public.Leader.Leader=Self;
    {FLDEmblemView& Minted=Public.Emblems.AddDefaulted_GetRef();Minted.Serial=1;Minted.Carrier=Rival;Minted.ExpireAtMs=80000;}
    In.LocalSeconds=101;Feed.Observe(In);
    const TArray<FString> Told={LDTerms::KillLine(TEXT("甲"),TEXT("你")),FString(LDTerms::CaptureOpened),FString(LDTerms::AirdropLanded),LDTerms::BossAppeared(LDTerms::Boss,0),
        LDTerms::LeaderSelf(FString()),LDTerms::EmblemMinted(TEXT("甲"))};
    TestTrue(TEXT("Each change is told once, oldest first so the newest sits at the bottom"),Texts()==Told);
    TestTrue(TEXT("Lines about the player are highlighted"),Feed.Lines()[0].bSelf&&!Feed.Lines()[1].bSelf&&Feed.Lines()[4].bSelf&&!Feed.Lines()[5].bSelf);
    {
        // The kill line carries the public seats and roster names for the lower third; other lines carry none.
        const LDHUD::FEventLine& Kill=Feed.Lines()[0];
        TestTrue(TEXT("A kill line names both seats from the roster"),Kill.bKill&&Kill.KillerSeat==1&&Kill.VictimSeat==0&&Kill.Cause==ELDKillCause::Contender);
        TestTrue(TEXT("A kill line keeps the public names, not the 你 of its text"),Kill.KillerName==TEXT("甲")&&Kill.VictimName==TEXT("我"));
        TestFalse(TEXT("A non-kill line is no kill"),Feed.Lines()[1].bKill);
    }
    In.LocalSeconds=102;Feed.Observe(In);
    TestEqual(TEXT("An unchanged state tells nothing again"),Feed.Lines().Num(),Told.Num());
    // The drop is claimed: everyone hears it is gone until the own claim serial says this screen took it.
    Public.Airdrop.Phase=ELDAirdropPhase::Claimed;In.LocalSeconds=103;Feed.Observe(In);
    TestEqual(TEXT("Beyond the row limit the oldest line leaves early"),Feed.Lines().Num(),LDHUD::FEventFeed::MaxLines);
    TestEqualSensitive(TEXT("A claim without the own serial only says the drop is gone"),Feed.Lines().Last().Text,LDTerms::AirdropTaken());
    // FL-06 A2: the own claim reads its receipt's XP and points.
    TArray<FLDFieldRewardView> DropRewards;
    {FLDFieldRewardView Mine;Mine.Event=TEXT("airdrop");Mine.Serial=2;Mine.XP=100;Mine.Result=ELDFieldRewardResult::Points;Mine.Points=2;DropRewards.Add(Mine);}
    In.OwnAirdropClaimSerial=2;In.OwnFieldRewards=&DropRewards;In.LocalSeconds=103.5;Feed.Observe(In);
    TestTrue(TEXT("The own claim, arriving later, relabels the shown line with the receipt's numbers"),
        Feed.Lines().Last().Text==LDTerms::AirdropOwnClaim(100,2)&&Feed.Lines().Last().bSelf);
    TestEqualSensitive(TEXT("The own claim names its XP, points and the recovery"),LDTerms::AirdropOwnClaim(100,2),
        FString(TEXT("你抢到了天降外卖 · +100 流量 +2 属性点，回血满劲加速")));
    In.OwnFieldRewards=nullptr;
    Public.Boss.Phase=ELDBossPhase::Down;Public.Boss.KilledBy=Rival;In.LocalSeconds=104;Feed.Observe(In);
    TestEqualSensitive(TEXT("A downed Boss names its last hit"),Feed.Lines().Last().Text,LDTerms::BossDownBy(TEXT("甲"),LDTerms::Boss));
    In.LocalSeconds=106.2;Feed.Observe(In);
    TestTrue(TEXT("Each line leaves after its five seconds"),Feed.Lines().Num()==2&&Feed.Lines()[0].Text.StartsWith(TEXT("你抢到了")));
    In.LocalSeconds=110;Feed.Observe(In);
    TestTrue(TEXT("All lines are gone once their time is up"),Feed.Lines().IsEmpty());
    // Sprays starting and freezing on the turf are the strip's, never feed lines; the emblem running out is told once.
    {FLDSprayView& Spray=Public.Sprays.AddDefaulted_GetRef();Spray.Contender=Self;Spray.bRunning=true;Spray.SinceMs=19000;}
    Public.CircleState=ELDCircleState::Spraying;In.LocalSeconds=111;Feed.Observe(In);
    TestTrue(TEXT("A spray starting is no event line"),Feed.Lines().IsEmpty());
    Public.Sprays[0].bRunning=false;Public.Sprays[0].KeptMs=1000;In.LocalSeconds=112;Feed.Observe(In);
    TestTrue(TEXT("A spray frozen by a zone is no event line"),Feed.Lines().IsEmpty());
    Public.Emblems.Reset();In.LocalSeconds=115;Feed.Observe(In);
    TestTrue(TEXT("An emblem gone without a delivery is told as expired once, to everyone"),
        Feed.Lines().Num()==1&&Feed.Lines()[0].Text==LDTerms::EmblemExpired&&!Feed.Lines()[0].bSelf);
    // A new match starts empty and does not tell the state it opens with.
    Public.Generation=4;Kills.Generation=4;Kills.Notices.Reset();Public.Sprays.Reset();In.LocalSeconds=120;Feed.Observe(In);
    TestTrue(TEXT("A new match starts with an empty feed"),Feed.Lines().IsEmpty());
    // #198 outer §5: a drop expiring unclaimed, the Boss leaving, and camp markers revealed, taken and expiring.
    Public.Airdrop.Serial=3;Public.Airdrop.Phase=ELDAirdropPhase::Expired;Public.Boss.Phase=ELDBossPhase::Left;Public.Boss.KilledBy.Invalidate();
    In.LocalSeconds=121;Feed.Observe(In);
    TestTrue(TEXT("An expired drop and a Boss that left are told"),
        Texts()==TArray<FString>({LDTerms::AirdropExpired(),LDTerms::BossLeft(LDTerms::Boss)}));
    In.LocalSeconds=130;Feed.Observe(In);
    FLDFieldMarkerView HighMark;HighMark.Segment=1;HighMark.Kind=ELDFieldMarkerKind::High;HighMark.CampId=TEXT("h03");
    HighMark.Phase=ELDFieldMarkerPhase::Revealed;HighMark.RevealAtMs=15000;HighMark.EndAtMs=180000;
    FLDFieldMarkerView EliteMark=HighMark;EliteMark.Kind=ELDFieldMarkerKind::Elite;EliteMark.CampId=TEXT("e03");
    FLDDemoContentDefinitions MarkContent;MarkContent.Parameters.CampMarkHighPoints=1;MarkContent.Parameters.CampMarkElitePoints=2;
    In.Content=&MarkContent;
    Public.Markers={HighMark,EliteMark};In.LocalSeconds=131;Feed.Observe(In);
    TestTrue(TEXT("A segment's reveal tells both markers with their points"),
        Texts()==TArray<FString>({FString(TEXT("中野挂牌 · 先清 +1 属性点")),FString(TEXT("大野挂牌 · 先清 +2 属性点"))}));
    Public.Markers[0].Phase=ELDFieldMarkerPhase::Claimed;In.LocalSeconds=132;Feed.Observe(In);
    TestTrue(TEXT("A taken marker never names who took it"),Feed.Lines().Last().Text==LDTerms::CampMarkTaken(true)&&!Feed.Lines().Last().bSelf);
    TArray<FLDFieldRewardView> OwnRewards;
    {FLDFieldRewardView Mine;Mine.Event=TEXT("camp_marker_high");Mine.Serial=1;Mine.Result=ELDFieldRewardResult::Points;Mine.Points=1;OwnRewards.Add(Mine);}
    In.OwnFieldRewards=&OwnRewards;In.LocalSeconds=132.5;Feed.Observe(In);
    TestTrue(TEXT("The own marker reward, arriving later, relabels the shown line with its points"),
        Feed.Lines().Last().Text==FString(TEXT("你领到中野挂牌 · +1 属性点"))&&Feed.Lines().Last().bSelf);
    Public.Markers[1].Phase=ELDFieldMarkerPhase::Expired;In.LocalSeconds=133;Feed.Observe(In);
    TestEqualSensitive(TEXT("An unclaimed marker expiring is told"),Feed.Lines().Last().Text,LDTerms::CampMarkExpired());
    const int32 Shown=Feed.Lines().Num();
    In.LocalSeconds=133.5;Feed.Observe(In);
    TestEqual(TEXT("Marker changes are told once"),Feed.Lines().Num(),Shown);
    // FL-06 B-2: the mini flag's and the arena's winners are public results, told once; the own win waits for its receipt's
    // points, and its receipt then stays out of the personal lane.
    In.LocalSeconds=140;Feed.Observe(In);
    Public.Objectives.SetNum(1);
    Public.Objectives[0].Serial=1;Public.Objectives[0].Kind=ELDObjectiveKind::MiniFlag;Public.Objectives[0].Phase=ELDObjectivePhase::Open;
    In.LocalSeconds=141;Feed.Observe(In);
    TestTrue(TEXT("An open flag is told once (FL-06)"),Feed.Lines().Num()==1&&Feed.Lines()[0].Text==LDTerms::ObjectiveOpened(true));
    Public.Objectives[0].Phase=ELDObjectivePhase::Won;Public.Objectives[0].Winner=Rival;In.LocalSeconds=142;Feed.Observe(In);
    TestTrue(TEXT("Another contender's flag win names him"),Feed.Lines().Num()==2&&Feed.Lines()[1].Text==LDTerms::MiniFlagWon(TEXT("甲"))
        &&Feed.Lines()[1].Text==FString(TEXT("甲 喷下了小旗"))&&!Feed.Lines()[1].bSelf);
    In.LocalSeconds=142.5;Feed.Observe(In);
    TestEqual(TEXT("A win is told once"),Feed.Lines().Num(),2);
    Public.Objectives[0]=FLDObjectiveView();Public.Objectives[0].Serial=2;Public.Objectives[0].Kind=ELDObjectiveKind::Arena;Public.Objectives[0].Phase=ELDObjectivePhase::Won;
    Public.Objectives[0].Winner=Self;In.LocalSeconds=143;Feed.Observe(In);
    TestTrue(TEXT("The own arena win is told with 你 before its receipt"),Feed.Lines().Last().Text==LDTerms::ArenaWon(TEXT("你"))&&Feed.Lines().Last().bSelf);
    {FLDFieldRewardView Mine;Mine.Event=TEXT("arena");Mine.Serial=2;Mine.Result=ELDFieldRewardResult::Points;Mine.Points=2;OwnRewards.Add(Mine);}
    In.LocalSeconds=143.5;Feed.Observe(In);
    TestEqualSensitive(TEXT("The receipt adds the own points once"),Feed.Lines().Last().Text,FString(TEXT("你 拿下擂台 · +2 属性点")));
    In.LocalSeconds=144;Feed.Observe(In);
    TestEqualSensitive(TEXT("The points are not added twice"),Feed.Lines().Last().Text,FString(TEXT("你 拿下擂台 · +2 属性点")));
    TestTrue(TEXT("Mid-field wins stay out of the personal lane"),LDFieldRewardEvent::InFeed(TEXT("mini_flag"))&&LDFieldRewardEvent::InFeed(TEXT("arena"))
        &&!LDFieldRewardEvent::InFeed(TEXT("locker")));
    FLDPublicMatchView NoWinner=Public;NoWinner.Objectives[0].Serial=3;NoWinner.Objectives[0].Kind=ELDObjectiveKind::MiniFlag;NoWinner.Objectives[0].Phase=ELDObjectivePhase::Expired;
    NoWinner.Objectives[0].Winner.Invalidate();In.Public=&NoWinner;In.LocalSeconds=150;Feed.Observe(In);
    TestTrue(TEXT("A flag nobody sprayed is told as void (FL-06)"),Feed.Lines().Num()==1&&Feed.Lines()[0].Text==LDTerms::ObjectiveExpired(true));
    In.LocalSeconds=151;Feed.Observe(In);
    TestEqual(TEXT("and only once"),Feed.Lines().Num(),1);
    return true;
}
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FLDHUDEventCalloutTest,"Lockdown.Rules.HUDEventCallout",EAutomationTestFlags::EditorContext|EAutomationTestFlags::EngineFilter)
bool FLDHUDEventCalloutTest::RunTest(const FString& Parameters)
{
    // 事件播报: the public contest events are flagged, shown in the live feed without Tab and called out with their places.
    const FGuid Self=FGuid::NewGuid(),Rival=FGuid::NewGuid();
    FLDLobbyView Lobby;
    {FLDLobbyMember Member;Member.ContenderId=Self;Member.Name=TEXT("我");Lobby.Members.Add(Member);}
    {FLDLobbyMember Member;Member.ContenderId=Rival;Member.Name=TEXT("甲");Lobby.Members.Add(Member);}
    FLDPublicMatchView Public;Public.Generation=3;Public.Phase=ELDMatchPhase::Development;Public.Boss.Phase=ELDBossPhase::Pending;
    FLDKillFeedView Kills;Kills.Generation=3;
    LDHUD::FEventFeedInput In;In.Public=&Public;In.Kills=&Kills;In.Lobby=&Lobby;In.Self=Self;In.bClock=true;In.NowMs=20000;In.LocalSeconds=100;
    In.LowCampName=LDTerms::CampLow;In.HighCampName=LDTerms::CampHigh;In.EliteCampName=LDTerms::CampElite;In.BossName=LDTerms::Boss;
    LDHUD::FEventFeed Feed;
    Feed.Observe(In);
    // A kill, a drop landing, the Boss appearing, a rival on hot search, F1's two flags opening and the F2 cold-zone locker.
    {FLDKillNotice Fresh;Fresh.Serial=1;Fresh.Cause=ELDKillCause::Contender;Fresh.Victim=Self;Fresh.Killer=Rival;Fresh.OccurredAtMs=19500;Kills.Notices.Add(Fresh);}
    Public.Airdrop.Serial=1;Public.Airdrop.Phase=ELDAirdropPhase::Landed;Public.Airdrop.PositionCm=FVector(3000.,-3000.,0.);
    Public.Boss.Phase=ELDBossPhase::Alive;
    Public.Leader.Leader=Rival;Public.Leader.CircleCentreCm=FVector(-5000.,0.,0.);
    for(const uint8 Slot:{uint8(0),uint8(1)})
    {
        FLDObjectiveView& Flag=Public.Objectives.AddDefaulted_GetRef();
        Flag.Serial=1;Flag.Slot=Slot;Flag.Kind=ELDObjectiveKind::MiniFlag;Flag.Phase=ELDObjectivePhase::Open;Flag.CentreCm=FVector(Slot==0?-2000.:2000.,0.,0.);
    }
    {FLDLockerView& Cold=Public.Lockers.AddDefaulted_GetRef();Cold.AnchorId=TEXT("locker_cold");Cold.PositionCm=FVector(0.,3000.,0.);Cold.bCold=true;}
    In.LocalSeconds=101;Feed.Observe(In);
    const TArray<LDHUD::FEventLine>& Lines=Feed.Lines();
    if(!TestEqual(TEXT("Six lines are told"),Lines.Num(),6)){return false;}
    TestTrue(TEXT("Another contender's kill is no public contest event; without Tab it shows as a picture row"),
        !Lines[0].bPublicEvent&&LDHUD::IsKillRow(Lines[0])&&LDHUD::ShowsInLiveFeed(Lines[0]));
    const LDHUD::EPublicEvent Kinds[]={LDHUD::EPublicEvent::Airdrop,LDHUD::EPublicEvent::Boss,LDHUD::EPublicEvent::Leader,LDHUD::EPublicEvent::Flags,
        LDHUD::EPublicEvent::ColdLocker};
    for(int32 Index=1;Index<Lines.Num();++Index)
    {
        TestTrue(FString::Printf(TEXT("Public line %d is flagged as its event and shows without Tab"),Index),
            Lines[Index].bPublicEvent&&Lines[Index].PublicEvent==Kinds[Index-1]&&!Lines[Index].bSelf&&!Lines[Index].bWarning&&LDHUD::ShowsInLiveFeed(Lines[Index]));
    }
    TestTrue(TEXT("Each told line has its own serial, oldest first"),Lines[0].Serial>0&&Lines[0].Serial<Lines[1].Serial&&Lines[4].Serial<Lines[5].Serial);
    TestTrue(TEXT("The fogged Boss has no place to point at"),Lines[2].EventSites.IsEmpty());
    TestEqual(TEXT("Both flags are the F1 line's sites"),Lines[4].EventSites.Num(),2);
    // L_Demo's north is world -Y, east +X.
    const FVector Origin=FVector::ZeroVector;
    const TPair<FVector,const TCHAR*> Compass[]={{FVector(0.,-1000.,0.),TEXT("北")},{FVector(1000.,-1000.,0.),TEXT("东北")},{FVector(1000.,0.,0.),TEXT("东")},
        {FVector(1000.,1000.,0.),TEXT("东南")},{FVector(0.,1000.,0.),TEXT("南")},{FVector(-1000.,1000.,0.),TEXT("西南")},{FVector(-1000.,0.,0.),TEXT("西")},
        {FVector(-1000.,-1000.,0.),TEXT("西北")},{FVector(300.,-1000.,0.),TEXT("北")}};
    for(const TPair<FVector,const TCHAR*>& Way:Compass)
    {TestEqualSensitive(FString::Printf(TEXT("(%.0f, %.0f) reads %s"),Way.Key.X,Way.Key.Y,Way.Value),LDHUD::CompassWord(Origin,Way.Key),FString(Way.Value));}
    TestTrue(TEXT("Standing on the spot names no direction"),LDHUD::CompassWord(Origin,FVector(50.,-50.,0.)).IsEmpty());
    TestEqualSensitive(TEXT("A distance reads in compact metres"),LDHUD::CompactMetres(4243.),FString(TEXT("42m")));
    TestEqualSensitive(TEXT("The drop reads its name, compass word and metres from the own feet"),LDHUD::CalloutText(Lines[1],&Origin),
        FString(TEXT("空投外卖落地 · 东北 42m")));
    const FVector NearEast(1500.,0.,0.);
    TestEqualSensitive(TEXT("Two flags read towards the nearer one"),LDHUD::CalloutText(Lines[4],&NearEast),FString(TEXT("双旗开喷 · 东 5m")));
    TestEqualSensitive(TEXT("Without the own feet only the name"),LDHUD::CalloutText(Lines[5],nullptr),FString(TEXT("冷区肥柜刷新")));
    TestEqualSensitive(TEXT("A rival on hot search reads towards his public circle"),LDHUD::CalloutText(Lines[3],&Origin),FString(TEXT("新热搜 · 甲 · 西 50m")));
    // The callouts: one at a time for ShowSeconds, the next when it ends, each line once.
    LDHUD::FEventCallouts Callouts;
    Callouts.Observe(Lines,3,101.);
    TestTrue(TEXT("The first public event is called out now"),Callouts.Current()&&Callouts.Current()->PublicEvent==LDHUD::EPublicEvent::Airdrop&&Callouts.StartedAt()==101.);
    Callouts.Observe(Lines,3,102.);
    TestTrue(TEXT("It holds within its time, the shown lines not queued again"),Callouts.Current()&&Callouts.Current()->PublicEvent==LDHUD::EPublicEvent::Airdrop);
    const double Step=LDHUD::FEventCallouts::ShowSeconds+.01;
    Callouts.Observe(Lines,3,101.+Step);
    TestTrue(TEXT("The next one follows when it ends"),Callouts.Current()&&Callouts.Current()->PublicEvent==LDHUD::EPublicEvent::Boss
        &&Callouts.StartedAt()==101.+Step);
    for(int32 Turn=2;Turn<=5;++Turn){Callouts.Observe(Lines,3,101.+Step*Turn);}
    TestFalse(TEXT("Each public event is called out once, then none"),Callouts.IsBusy());
    // Beyond MaxQueued waiting lines the oldest waiting ones leave, never the one shown.
    TArray<LDHUD::FEventLine> Burst;
    for(uint64 Serial=100;Serial<uint64(100+LDHUD::FEventCallouts::MaxQueued+3);++Serial)
    {LDHUD::FEventLine& Line=Burst.AddDefaulted_GetRef();Line.Serial=Serial;Line.bPublicEvent=true;Line.CalloutTitle=FString::Printf(TEXT("%llu"),Serial);}
    Callouts.Observe(MakeArrayView(Burst.GetData(),1),3,200.);
    Callouts.Observe(Burst,3,201.);
    TestTrue(TEXT("The shown one stays through a burst"),Callouts.Current()&&Callouts.Current()->Serial==100);
    Callouts.Observe(Burst,3,200.+Step);
    TestTrue(TEXT("The oldest waiting ones left: the next shown is the oldest kept"),Callouts.Current()&&Callouts.Current()->Serial==103);
    // 终局狂潮: the final's second hotspot joining is one public event without a place, called out by its line, told once.
    Public.Daily.Active=ELDDailyModifier::Ice;Public.Daily.SecondaryActive=ELDDailyModifier::Pinball;Public.Daily.SecondaryAtMs=20000;
    In.LocalSeconds=103;Feed.Observe(In);
    const auto CountOvertime=[&Feed]()
    {
        int32 Count=0;
        for(const LDHUD::FEventLine& Each:Feed.Lines()){Count+=Each.PublicEvent==LDHUD::EPublicEvent::Overtime?1:0;}
        return Count;
    };
    const LDHUD::FEventLine* Overtime=Feed.Lines().FindByPredicate([](const LDHUD::FEventLine& Each){return Each.PublicEvent==LDHUD::EPublicEvent::Overtime;});
    TestTrue(TEXT("The second hotspot joining is a public event with no place"),
        Overtime&&Overtime->bPublicEvent&&Overtime->EventSites.IsEmpty()&&LDHUD::ShowsInLiveFeed(*Overtime));
    TestEqualSensitive(TEXT("It is called out by its line"),Overtime?LDHUD::CalloutText(*Overtime,&Origin):FString(),
        FString(TEXT("终局狂潮 · 追加热点：【弹球机】")));
    TestTrue(TEXT("Both hotspots rule in the public view"),Public.Daily.Has(ELDDailyModifier::Ice)&&Public.Daily.Has(ELDDailyModifier::Pinball)
        &&!Public.Daily.Has(ELDDailyModifier::Bumper));
    In.LocalSeconds=103.5;Feed.Observe(In);
    TestEqual(TEXT("It is told once"),CountOvertime(),1);
    Callouts.Observe(Lines,4,300.);
    TestFalse(TEXT("A new match starts with no callout"),Callouts.IsBusy());
    return true;
}
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FLDHUDChoicesFoldTest,"Lockdown.Rules.HUDChoicesFold",EAutomationTestFlags::EditorContext|EAutomationTestFlags::EngineFilter)
bool FLDHUDChoicesFoldTest::RunTest(const FString& Parameters)
{
    const double Wait=LDHUD::FChoicesFold::AutoOpenSeconds;
    {
        LDHUD::FChoicesFold Fold;
        TestFalse(TEXT("A closed panel never folds"),Fold.ShouldFold(100.,false,true));
        Fold.Opened(true,10.);
        TestTrue(TEXT("The opening's automatic open is marked automatic"),Fold.IsAutomatic());
        TestFalse(TEXT("The automatic open stays while its few seconds run"),Fold.ShouldFold(10.+Wait-.01,false,false));
        TestTrue(TEXT("The automatic open folds back to the pending pill after its few seconds"),Fold.ShouldFold(10.+Wait,false,false));
        Fold.Closed();
        TestFalse(TEXT("A folded panel is closed"),Fold.IsAutomatic()||Fold.ShouldFold(10.+Wait+1.,false,true));
    }
    {
        LDHUD::FChoicesFold Fold;Fold.Opened(true,0.);
        TestTrue(TEXT("An own hit folds the automatic opening at once"),Fold.ShouldFold(1.,false,true));
    }
    {
        LDHUD::FChoicesFold Fold;Fold.Opened(true,0.);
        TestFalse(TEXT("A previewed card or a request in flight keeps the panel open"),Fold.ShouldFold(Wait+1.,true,true));
        TestFalse(TEXT("Engaging makes the automatic open the player's own: neither time nor hits fold it"),
            Fold.IsAutomatic()||Fold.ShouldFold(Wait+60.,false,false)||Fold.ShouldFold(Wait+61.,false,true));
    }
    {
        // #222: the player builds in combat and in a rest through the real UI, so a panel the player opened stays open.
        LDHUD::FChoicesFold Fold;Fold.Opened(false,0.);
        TestFalse(TEXT("A panel the player opened never times out and never folds on a hit"),Fold.IsAutomatic()||Fold.ShouldFold(600.,false,false)
            ||Fold.ShouldFold(601.,false,true));
    }
    {
        // The HUD reads hits from the same own-body changes the world feedback floats: lost health or an absorbed shield.
        LDWorldFeedback::FTracker Hits;FLDCombatOwnerView Combat;Combat.Generation=4;Combat.Life=2;Combat.bHasBody=true;Combat.Revision=1;Combat.HPP2=50000;Combat.MaxHPP2=60000;
        FLDCombatStatusView Shield;Shield.StatusId=uint8(ELDDemoStatusId::Shield);Shield.ExpiresAtMs=90000;Shield.AmountP2=3000;Combat.Statuses.Add(Shield);Combat.ShieldP2=3000;Combat.AsOfMs=1000;
        LDWorldFeedback::FSample Body;Body.Match=4;Body.Life=2;Body.LifePhase=ELDLifePhase::Alive;Body.OwnCombat=&Combat;
        auto Observe=[&Hits,&Body](){TArray<LDWorldFeedback::FEvent> Events;Hits.Observe(Body,Events);return Events;};
        auto IsHit=[](const TArray<LDWorldFeedback::FEvent>& Events){return Events.ContainsByPredicate([](const LDWorldFeedback::FEvent& Event)
            {return Event.bOwn&&(Event.Kind==LDWorldFeedback::EKind::DamageTaken||Event.Kind==LDWorldFeedback::EKind::ShieldAbsorbed);});};
        TestFalse(TEXT("The first own-body sample only primes"),IsHit(Observe()));
        Combat.Revision=2;Combat.ShieldP2=1000;Combat.Statuses[0].AmountP2=1000;Combat.AsOfMs=1500;
        TestTrue(TEXT("A hit fully absorbed by the shield is a hit"),IsHit(Observe()));
        Combat.Revision=3;Combat.ShieldP2=0;Combat.Statuses.Reset();Combat.HPP2=48000;Combat.AsOfMs=2000;
        TestTrue(TEXT("Lost health is a hit"),IsHit(Observe()));
        Combat.Revision=4;Combat.HPP2=48100;Combat.AsOfMs=3000;
        TestFalse(TEXT("Regeneration is not a hit"),IsHit(Observe()));
    }
    return true;
}
// Spec §12 结算“本局最离谱”: one row per contender of the result in its order (at most six), its longest chain as step names and its
// strongest hit as source, points and the share of that target's max HP; nothing for another result.
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FLDHUDBuildGateTest,"Lockdown.Rules.HUDBuildGate",EAutomationTestFlags::EditorContext|EAutomationTestFlags::EngineFilter)
bool FLDHUDBuildGateTest::RunTest(const FString& Parameters)
{
    // #198 growth panel: the disabled reasons follow the server's command gate (a hint only; the server decides each command).
    using EStage=LDProgression::EMatchStage;
    LDHUD::FBuildGateView Gate=LDHUD::BuildGate(EStage::Rest,ELDLifePhase::Alive);
    TestTrue(TEXT("A rest build window allows every build step and rest service"),Gate.bCanDeliver&&Gate.bCanAllocate&&Gate.bCanInstall
        &&Gate.bCanShop&&Gate.bCanRespec&&Gate.bInRest
        &&Gate.DeliverBlocked.IsEmpty()&&Gate.AllocateBlocked.IsEmpty()&&Gate.ShopBlocked.IsEmpty());
    Gate=LDHUD::BuildGate(EStage::RestLocked,ELDLifePhase::Alive);
    TestTrue(TEXT("#222: the return step keeps the own build open and locks only the rest services"),Gate.bCanDeliver&&Gate.bCanAllocate
        &&Gate.bCanInstall&&!Gate.bCanShop&&!Gate.bCanRespec&&Gate.bInRest);
    TestEqualSensitive(TEXT("The locked reason names the lock"),Gate.ShopBlocked,LDHUD::GrowthReasonText(ELDGrowthReason::BuildLocked));
    Gate=LDHUD::BuildGate(EStage::Rest,ELDLifePhase::Dead);
    TestTrue(TEXT("#222: a dead contender in a rest delivers, allocates and installs; the services wait for a living body"),
        Gate.bCanDeliver&&Gate.bCanAllocate&&Gate.bCanInstall&&!Gate.bCanShop);
    Gate=LDHUD::BuildGate(EStage::Live,ELDLifePhase::Alive);
    TestTrue(TEXT("Field cards and installs are open while delivery remains a planning operation"),
        Gate.bCanAllocate&&Gate.AllocateBlocked.IsEmpty()&&!Gate.bCanDeliver&&Gate.bCanInstall&&Gate.bCanCardOffer
        &&Gate.DeliverBlocked==LDHUD::BuildBlockedText(ELDGrowthReason::FieldBuild));
    TestTrue(TEXT("The field hides the rest services and names why they are refused"),!Gate.bInRest&&!Gate.bCanShop&&!Gate.bCanRespec
        &&Gate.ShopBlocked==LDHUD::GrowthReasonText(ELDGrowthReason::NotRestWindow));
    Gate=LDHUD::BuildGate(EStage::Live,ELDLifePhase::Dead);
    TestTrue(TEXT("#222: a dead contender on the field builds as well"),Gate.bCanDeliver&&Gate.bCanAllocate&&Gate.bCanInstall);
    Gate=LDHUD::BuildGate(EStage::Closed,ELDLifePhase::Alive);
    TestTrue(TEXT("Results close every build step with a reason"),!Gate.bCanDeliver&&!Gate.bCanAllocate&&!Gate.bCanInstall
        &&Gate.DeliverBlocked==TEXT("现在不是成长时段"));
    TestFalse(TEXT("An unspawned contender sends nothing"),LDHUD::BuildGate(EStage::Rest,ELDLifePhase::Unspawned).bCanDeliver);
    {
        // The stage comes from the public match the same way the server reads it.
        FLDTimelineView Timeline;Timeline.Stage=ELDMatchStage::Rest;Timeline.Step=ELDRestStep::Build;
        TestTrue(TEXT("A rest's build step is the rest build window"),LDProgression::StageForPublic(ELDMatchPhase::Rest,Timeline)==EStage::Rest);
        Timeline.Step=ELDRestStep::Return;
        TestTrue(TEXT("The return countdown locks the build"),LDProgression::StageForPublic(ELDMatchPhase::Rest,Timeline)==EStage::RestLocked);
        TestTrue(TEXT("A field segment is live"),LDProgression::StageForPublic(ELDMatchPhase::Development,FLDTimelineView())==EStage::Live);
        FLDTimelineView FinalField;
        FinalField.Stage=ELDMatchStage::FinalField;
        TestTrue(TEXT("The final field keeps the build adjustable"),
            LDProgression::StageForPublic(ELDMatchPhase::Development,FinalField)==EStage::FinalField
            && LDProgression::StageForPublic(ELDMatchPhase::CaptureOpen,FinalField)==EStage::FinalField);
        TestTrue(TEXT("Results are closed"),LDProgression::StageForPublic(ELDMatchPhase::Results,FLDTimelineView())==EStage::Closed);
    }

    // Receipt lines: a delivery put into a slot, or the points added and left.
    FLDBuildReceipt Receipt;Receipt.Header.Outcome=ELDReceiptOutcome::Applied;Receipt.Kind=ELDBuildCommandKind::SetDelivery;
    Receipt.DefinitionId=TEXT("hud_rules_fixture_bolt");Receipt.LearnedSlot=2;
    TestEqualSensitive(TEXT("A delivery names its slot"),LDHUD::BuildReceiptText(Receipt,nullptr),FString(TEXT("已学到 E：hud_rules_fixture_bolt")));
    {
        // The slot reads as the key the HUD shows for it (rebound keys, dragged slot order), never the server's letter.
        LDHUD::FSlotKeys Shown;Shown.Keys[0]=TEXT("E");Shown.Keys[1]=TEXT("Z");Shown.Keys[2]=TEXT("W");
        TestEqualSensitive(TEXT("A delivery names the slot's shown key"),LDHUD::BuildReceiptText(Receipt,nullptr,Shown),FString(TEXT("已学到 W：hud_rules_fixture_bolt")));
        TestEqualSensitive(TEXT("Each server slot reads its shown key"),Shown.Of(0)+Shown.Of(1)+Shown.Of(2),FString(TEXT("EZW")));
        TestEqualSensitive(TEXT("An unset key reads as the server slot"),LDHUD::FSlotKeys().Of(1),FString(TEXT("W")));
    }
    Receipt.DefinitionId=NAME_None;
    TestEqualSensitive(TEXT("A receipt without a result never claims one"),LDHUD::BuildReceiptText(Receipt,nullptr),FString(TEXT("回执缺少结果。")));
    Receipt.Kind=ELDBuildCommandKind::AllocatePoints;Receipt.PointsSpent={2,0,1,0,0};Receipt.UnspentPointsAfter=3;
    TestEqualSensitive(TEXT("An allocation names the points added and left"),LDHUD::BuildReceiptText(Receipt,nullptr),LDTerms::PointsAdded(3,3));
    Receipt.Header.Family=ELDGrowthFamily::Build;Receipt.Header.Generation=3;Receipt.Header.OriginalLife=2;Receipt.Header.RequestId=7;
    Receipt.Header.Revisions.bHasBuild=true;Receipt.Header.Revisions.BuildRevision=9;
    TestTrue(TEXT("A confirmed allocation in this life may show success feedback"),LDHUD::AppliedStatFeedback(Receipt,3,2,7,5));
    TestFalse(TEXT("Another life cannot replay allocation feedback"),LDHUD::AppliedStatFeedback(Receipt,3,3,7,5));
    TestFalse(TEXT("Another match cannot replay allocation feedback"),LDHUD::AppliedStatFeedback(Receipt,4,2,7,5));
    TestFalse(TEXT("Another request cannot replay allocation feedback"),LDHUD::AppliedStatFeedback(Receipt,3,2,8,5));
    TestFalse(TEXT("An unassigned request cannot show allocation feedback"),LDHUD::AppliedStatFeedback(Receipt,3,2,0,5));
    Receipt.Header.Outcome=ELDReceiptOutcome::Rejected;
    TestFalse(TEXT("A refused allocation cannot show success feedback"),LDHUD::AppliedStatFeedback(Receipt,3,2,7,5));
    Receipt.Header.Outcome=ELDReceiptOutcome::Applied;
    TestFalse(TEXT("An incomplete allocation cannot show success feedback"),LDHUD::AppliedStatFeedback(Receipt,3,2,7,4));
    Receipt.Header.Revisions.bHasBuild=false;
    TestFalse(TEXT("Feedback waits for a committed build revision"),LDHUD::AppliedStatFeedback(Receipt,3,2,7,5));
    Receipt.Kind=ELDBuildCommandKind::SkipCards;Receipt.PointsDelta=1;
    TestEqualSensitive(TEXT("A skipped card offer names the stat points paid"),LDHUD::BuildReceiptText(Receipt,nullptr),LDTerms::PointsGained(1));
    Receipt.Header.Outcome=ELDReceiptOutcome::Rejected;Receipt.Header.Reason=uint16(ELDGrowthReason::NotEnoughPoints);
    TestEqualSensitive(TEXT("A refused command names its reason"),LDHUD::BuildReceiptText(Receipt,nullptr),FString(TEXT("没有生效：属性点不够")));
    {
        // #198 rest services: each applied receipt names what it did; a missing field never reads as a success.
        FLDBuildReceipt Rest;Rest.Header.Outcome=ELDReceiptOutcome::Applied;
        Rest.Kind=ELDBuildCommandKind::Respec;Rest.PointsRefunded=5;Rest.UnspentPointsAfter=7;
        TestEqualSensitive(TEXT("A respec names the refund and the unspent points"),LDHUD::BuildReceiptText(Rest,nullptr),LDTerms::Respecced(5,7));
        Rest.Header.Outcome=ELDReceiptOutcome::Rejected;Rest.Header.Reason=uint16(ELDGrowthReason::ShopSoldOut);
        TestEqualSensitive(TEXT("A refused rest service names its reason"),LDHUD::BuildReceiptText(Rest,nullptr),
            FString(TEXT("没有生效："))+LDHUD::GrowthReasonText(ELDGrowthReason::ShopSoldOut));
        const ELDGrowthReason RestReasons[]={ELDGrowthReason::BuildLocked,
            ELDGrowthReason::NothingToRespec,ELDGrowthReason::NotRestWindow,
            ELDGrowthReason::ShopSoldOut,ELDGrowthReason::ShopStale,ELDGrowthReason::BuildCardLimit,ELDGrowthReason::NoShop};
        TSet<FString> Seen;
        for(const ELDGrowthReason Reason:RestReasons)
        {
            const FString Text=LDHUD::GrowthReasonText(Reason);bool bDuplicate=false;Seen.Add(Text,&bDuplicate);
            TestTrue(FString::Printf(TEXT("Rest reason %d has its own player text"),int32(Reason)),!Text.IsEmpty()&&!Text.StartsWith(TEXT("未知原因"))&&!bDuplicate);
        }
    }

    FLDProgressionView View;View.bValid=true;View.Generation=5;View.UnspentPoints=3;
    for(uint8 Key=0;Key<3;++Key){FLDActiveSlotView& Held=View.Actives.AddDefaulted_GetRef();Held.Slot=Key;Held.DefinitionId=FName(*FString::Printf(TEXT("held_%d"),Key));}
    TestTrue(TEXT("The slot reads come from the view"),LDHUD::ActiveInSlot(View,1)==FName(TEXT("held_1"))&&LDHUD::SlotKey(1)==TEXT("W"));
    FLDStatPointsView& Physique=View.StatPoints.AddDefaulted_GetRef();Physique.StatId=TEXT("stat_physique");Physique.Points=4;
    TestTrue(TEXT("Stat points come from the view, 0 for an unlisted stat"),LDHUD::StatPointsOf(View,TEXT("stat_physique"))==4&&LDHUD::StatPointsOf(View,TEXT("stat_brains"))==0);

    // D10 auto-open: once per match, for the first view of the opening card offer; later offers and points never.
    LDHUD::FGrowthAutoOpen AutoOpen;FLDProgressionView Growth;Growth.bValid=true;Growth.Generation=7;Growth.UnspentPoints=3;
    TestFalse(TEXT("Points without the opening offer open nothing"),AutoOpen.Observe(Growth,7));
    Growth.bHasCardOffer=true;Growth.CardOffer.OfferId=FGuid::NewGuid();Growth.CardOffer.Source=ELDCardOfferSource::Opening;
    Growth.CardOffer.Options={FName(TEXT("hud_rules_fixture_card"))};
    TestTrue(TEXT("The first view with the opening card offer opens the panel"),AutoOpen.Observe(Growth,7));
    TestFalse(TEXT("The same view does not open it again"),AutoOpen.Observe(Growth,7));
    Growth.bHasCardOffer=false;Growth.UnspentPoints=6;
    TestFalse(TEXT("Newly earned points open nothing"),AutoOpen.Observe(Growth,7));
    TestFalse(TEXT("A view of another match opens nothing"),AutoOpen.Observe(Growth,8));
    Growth.Generation=8;Growth.bHasCardOffer=true;Growth.CardOffer.OfferId=FGuid::NewGuid();
    TestTrue(TEXT("A new match's opening offer opens it again"),AutoOpen.Observe(Growth,8));
    return true;
}



IMPLEMENT_SIMPLE_AUTOMATION_TEST(FLDHUDFieldRewardNoticesTest,"Lockdown.Rules.HUDFieldRewardNotices",EAutomationTestFlags::EditorContext|EAutomationTestFlags::EngineFilter)
bool FLDHUDFieldRewardNoticesTest::RunTest(const FString& Parameters)
{
    // #198 G: each field reward names its event, XP and what its build part gave; the watch tells each new entry once.
    const auto Reward=[](const TCHAR* Event,uint64 Serial,int64 XP,ELDFieldRewardResult Result)
    {FLDFieldRewardView View;View.Event=Event;View.Serial=Serial;View.XP=XP;View.Result=Result;return View;};
    const FString XP=FString::Printf(TEXT("+200 %s"),LDTerms::Experience);
    FLDFieldRewardView Airdrop=Reward(TEXT("airdrop"),1,200,ELDFieldRewardResult::Points);Airdrop.Points=1;
    TestEqualSensitive(TEXT("An airdrop names the event, the XP and its points"),LDHUD::FieldRewardNotice(Airdrop,nullptr),
        FString(LDTerms::Airdrop)+TEXT("：")+XP+TEXT("，+1 属性点"));
    FLDDemoContentDefinitions BossContent;BossContent.Parameters.BossStatPoints=3;
    TestEqualSensitive(TEXT("A Boss kill names its stat bonus from REWARD.BossStatPoints"),
        LDHUD::FieldRewardNotice(Reward(TEXT("boss"),1,0,ELDFieldRewardResult::StatBonus),&BossContent),
        FString(LDTerms::Boss)+TEXT("：五维各 +3"));
    TestEqualSensitive(TEXT("Without content the Boss bonus is not guessed"),
        LDHUD::FieldRewardNotice(Reward(TEXT("boss"),1,0,ELDFieldRewardResult::StatBonus),nullptr),
        FString(LDTerms::Boss)+TEXT("：奖励记录缺少内容"));
    TestEqualSensitive(TEXT("A bounty offer readies its three-choice"),
        LDHUD::FieldRewardNotice(Reward(TEXT("camp_marker_elite"),4,0,ELDFieldRewardResult::CardOffer),nullptr),
        FString(LDTerms::FieldRewardEliteCamp)+TEXT("：")+LDTerms::FieldRewardCards());
    TestEqualSensitive(TEXT("XP alone is still told"),LDHUD::FieldRewardNotice(Reward(TEXT("airdrop"),7,200,ELDFieldRewardResult::None),nullptr),
        FString(LDTerms::Airdrop)+TEXT("：")+XP);
    TestTrue(TEXT("An unknown event is named as unknown, never as another event"),LDHUD::FieldRewardEventName(TEXT("hud_fixture_event")).StartsWith(TEXT("未知事件")));
    // Every event the authority pays names its own source.
    TestEqualSensitive(TEXT("The final turf spray names its event"),LDHUD::FieldRewardEventName(TEXT("final_spray")),FString(LDTerms::TurfGoalSpray));
    for(const TCHAR* Rain:{TEXT("daily_airdrop_1"),TEXT("daily_airdrop_2"),TEXT("daily_airdrop_3")})
    {
        TestEqualSensitive(FString::Printf(TEXT("%s names the rain hotspot"),Rain),LDHUD::FieldRewardEventName(Rain),
            FString(LDTerms::DailyName(ELDDailyModifier::AirdropRain)));
    }
    for(const ELDCampAffix Affix:{ELDCampAffix::Fridge,ELDCampAffix::Bonus,ELDCampAffix::Audit})
    {
        const FString Event=FString::Printf(TEXT("%s_camp_hud_fixture"),LDPacing::AffixId(Affix));
        TestEqualSensitive(FString::Printf(TEXT("%s names its camp affix"),*Event),LDHUD::FieldRewardEventName(FName(*Event)),
            FString(LDTerms::AffixName(Affix)));
    }
    TestTrue(TEXT("A bare affix id with no camp stays unknown"),LDHUD::FieldRewardEventName(TEXT("ca_fridge_")).StartsWith(TEXT("未知事件")));
    TestTrue(TEXT("A rain drop past the third segment stays unknown"),LDHUD::FieldRewardEventName(TEXT("daily_airdrop_4")).StartsWith(TEXT("未知事件")));
    TestTrue(TEXT("Nothing to tell is empty"),LDHUD::FieldRewardNotice(Reward(TEXT("airdrop"),9,0,ELDFieldRewardResult::None),nullptr).IsEmpty());

    // New entries since a known count, oldest first.
    FLDProgressionView View;View.bValid=true;View.Generation=3;
    View.FieldRewards={Reward(TEXT("airdrop"),1,200,ELDFieldRewardResult::CardOffer),Reward(TEXT("boss"),1,0,ELDFieldRewardResult::CardOffer)};
    TArray<FLDFieldRewardView> Fresh=LDHUD::NewFieldRewards(View,1);
    TestTrue(TEXT("Entries past the known count"),Fresh.Num()==1&&Fresh[0].Event==FName(TEXT("boss")));
    TestTrue(TEXT("Nothing past the end"),LDHUD::NewFieldRewards(View,2).IsEmpty()&&LDHUD::NewFieldRewards(View,5).IsEmpty());
    TestEqual(TEXT("A negative count reads from the start"),LDHUD::NewFieldRewards(View,-1).Num(),2);

    // The watch: the first view of a match primes, later entries are told once, another match's view tells nothing.
    LDHUD::FFieldRewardWatch Watch;
    TestTrue(TEXT("The first view primes and replays nothing"),Watch.Observe(&View,3).IsEmpty());
    View.FieldRewards.Add(Reward(TEXT("camp_marker_elite"),2,0,ELDFieldRewardResult::CardOffer));
    Fresh=Watch.Observe(&View,3);
    TestTrue(TEXT("A new entry is told"),Fresh.Num()==1&&Fresh[0].Event==FName(TEXT("camp_marker_elite"))&&Fresh[0].Serial==2);
    TestTrue(TEXT("The same view tells it only once"),Watch.Observe(&View,3).IsEmpty());
    View.FieldRewards.Add(Reward(TEXT("airdrop"),3,200,ELDFieldRewardResult::CardOffer));
    TestTrue(TEXT("A view of another match tells nothing"),Watch.Observe(&View,4).IsEmpty()&&Watch.Observe(nullptr,3).IsEmpty());
    TestEqual(TEXT("The entry is still told for its own match"),Watch.Observe(&View,3).Num(),1);
    View.Generation=4;
    TestTrue(TEXT("A new match primes again"),Watch.Observe(&View,4).IsEmpty());

    return true;
}
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FLDHUDDevTestPanelTest,"Lockdown.Rules.HUDDevTestPanel",EAutomationTestFlags::EditorContext|EAutomationTestFlags::EngineFilter)
bool FLDHUDDevTestPanelTest::RunTest(const FString& Parameters)
{
    LDTestApprovedDisplay::FScopedTable FixtureNames;if(!FixtureNames.RegisterFixture(*this,HudFixtureTable,HudFixtureIds,HudFixtureNames)){return false;}
    // Entries are exact: a malformed amount or value is refused locally and sends nothing.
    int64 Value=0;
    TestTrue(TEXT("A positive amount parses exactly"),LDDevTest::ParseAmount(TEXT(" 120 "),Value)&&Value==120);
    int32 AmountRefusals=0;
    for(const TCHAR* Bad:{TEXT(""),TEXT("0"),TEXT("-5"),TEXT("1.5"),TEXT("12a"),TEXT("1234567890123456789")}){AmountRefusals+=LDDevTest::ParseAmount(Bad,Value)?0:1;}
    TestEqual(TEXT("Empty, zero, signed, fractional, non-digit and over-long amounts are refused"),AmountRefusals,6);
    TestTrue(TEXT("Two decimals scale to P2 / basis points"),LDDevTest::ParseScaled(TEXT("12.5"),2,Value)&&Value==1250&&LDDevTest::ParseScaled(TEXT("7"),2,Value)&&Value==700);
    TestTrue(TEXT("Whole centimetres scale by one"),LDDevTest::ParseScaled(TEXT("40"),0,Value)&&Value==40&&LDDevTest::ParseScaled(TEXT("0"),2,Value)&&Value==0);
    int32 ValueRefusals=0;
    for(const TPair<const TCHAR*,int32>& Bad:{TPair<const TCHAR*,int32>(TEXT("1.234"),2),{TEXT("1.5"),0},{TEXT("-1"),2},{TEXT(".5"),2},{TEXT("5."),2},{TEXT("1e3"),2}})
    {ValueRefusals+=LDDevTest::ParseScaled(Bad.Key,Bad.Value,Value)?0:1;}
    TestEqual(TEXT("Extra decimals, signs, missing digits and exponents are refused, never rounded"),ValueRefusals,6);
    // One settable field per permanent build stat, each shown in its projected attribute row.
    const TConstArrayView<LDDevTest::FStatField> Fields=LDDevTest::StatFields();
    TSet<uint8> Stats;TSet<FString> Names;bool bRowsValid=true;
    for(const LDDevTest::FStatField& Field:Fields)
    {
        Stats.Add(Field.Stat);Names.Add(Field.ConsoleName);
        bRowsValid&=Field.Attribute<uint8(ELDProjectedAttribute::Count)&&Field.Stat!=uint8(ELDDemoBonusStat::ADBonusRatio);
    }
    TestTrue(TEXT("Nine distinct permanent stats, never the conditional AD ratio"),Fields.Num()==9&&Stats.Num()==9&&Names.Num()==9&&bRowsValid);
    const LDDevTest::FStatField* Crit=Fields.FindByPredicate([](const LDDevTest::FStatField& F){return F.Stat==uint8(ELDDemoBonusStat::CritChanceBonusRatio);});
    const LDDevTest::FStatField* Range=Fields.FindByPredicate([](const LDDevTest::FStatField& F){return F.Stat==uint8(ELDDemoBonusStat::AttackRangeCmFlat);});
    TestTrue(TEXT("Fields name the stat in player terms with the entry unit"),Crit&&Range&&LDDevPanel::StatLabel(*Crit)==LDTerms::CritChance()+TEXT("（百分点）")
        &&LDDevPanel::StatLabel(*Range).EndsWith(TEXT("（米）")));

    FLDProgressionView Progression;Progression.bValid=true;Progression.Level=3;Progression.CumulativeXP=450;Progression.UnspentPoints=4;

    // Own state lines: an unprojected view reads as syncing, never as 0.
    TestEqualSensitive(TEXT("Nothing projected is syncing"),LDDevPanel::StatusLine(nullptr),FString(TEXT("等级 同步中")));
    TestEqualSensitive(TEXT("Level, XP and unspent points"),LDDevPanel::StatusLine(&Progression),
        FString::Printf(TEXT("等级 3 · %s 450 · 属性点 4"),LDTerms::Experience));
    TestEqualSensitive(TEXT("An attribute without a projected row is syncing"),LDDevPanel::AttributeLine(nullptr,uint8(ELDProjectedAttribute::AD)),FString(TEXT("同步中")));
    FLDCombatOwnerView Combat;FLDCombatAttributeRowView AD;AD.Attribute=uint8(ELDProjectedAttribute::AD);
    for(FLDDemoRational* Term:{&AD.Base,&AD.Level,&AD.Choices,&AD.PercentBonus,&AD.Dev,&AD.DevPercent,&AD.Temporary,&AD.TemporaryPercent,&AD.Final})
    {Term->Numerator=0;Term->Denominator=1;}
    AD.Base.Numerator=50;AD.Dev.Numerator=12;AD.Final.Numerator=62;Combat.Attributes.Add(AD);
    const FString ADLine=LDDevPanel::AttributeLine(&Combat,uint8(ELDProjectedAttribute::AD));
    TestTrue(TEXT("The committed final value shows with the test layer among its sources"),ADLine.StartsWith(TEXT("当前 62"))&&ADLine.Contains(TEXT("测试")));
    TestTrue(TEXT("Cooldown counts down with the authority clock and clamps at zero"),
        LDDevPanel::CooldownRemaining(3000,true,1500)==TEXT("1.50s")
        &&LDDevPanel::CooldownRemaining(3000,true,3500)==TEXT("0.00s"));
    TestEqualSensitive(TEXT("An unavailable authority clock is not mistaken for a cooldown"),
        LDDevPanel::CooldownRemaining(3000,false,0),FString(TEXT("同步中")));

    // The authority's answer, never a guessed success.
    FLDDevTestResult Result;Result.Status=ELDAdmissionStatus::AdmissionRejected;Result.Reason=uint16(ELDGrowthReason::NotAuthority);
    TestTrue(TEXT("An admission refusal names its reason"),LDDevPanel::ResultLine(Result).StartsWith(TEXT("请求被拒绝（")));
    Result.Status=ELDAdmissionStatus::Final;Result.bHasReceipt=true;Result.Receipt.Op=ELDDevTestOp::GrantExperience;Result.Receipt.Header.Outcome=ELDReceiptOutcome::Applied;
    TestEqualSensitive(TEXT("An applied receipt says so"),LDDevPanel::ResultLine(Result),FString(TEXT("加"))+LDTerms::Experience+TEXT(" 已生效"));
    Result.Receipt.Header.Outcome=ELDReceiptOutcome::Rejected;Result.Receipt.Header.Reason=uint16(ELDGrowthReason::DataNotReady);
    TestTrue(TEXT("A refused receipt names the op and its reason"),LDDevPanel::ResultLine(Result).StartsWith(FString(TEXT("加"))+LDTerms::Experience+TEXT(" 被拒绝（")));
    Result.Status=ELDAdmissionStatus::AcceptedPending;Result.bHasReceipt=false;
    TestTrue(TEXT("An admitted command waits for its commit"),LDDevPanel::ResultLine(Result).StartsWith(TEXT("已受理")));

    // A closed menu can survive garbage collection before Slate first measures its two selected labels.
    UWorld* World=UWorld::CreateWorld(EWorldType::Game,false);
    if(!TestNotNull(TEXT("The test menu has a world"),World)){return false;}
    ON_SCOPE_EXIT{World->DestroyWorld(false);};
    TStrongObjectPtr<ULDDevTestPanel> Panel(NewObject<ULDDevTestPanel>(World));
    Panel->Initialize();
    const TSharedRef<SWidget> Menu=Panel->TakeWidget();
    int32 Repeated=0;
    Panel->Submit=[&Repeated](ELDDevTestOp Op,int64 Amount,ELDGrowthReason&,FName,uint8,uint8)
    {if(Op==ELDDevTestOp::GrantExperience&&Amount==15){++Repeated;}return uint64(1);};
    Panel->Send(ELDDevTestOp::GrantExperience,15);
    Panel->RepeatLast();
    TestEqual(TEXT("Repeat resubmits the same authority intent through the ordinary command path"),Repeated,2);
    Panel->Submit={};
    auto* PracticeSection=Cast<UPanelWidget>(Panel->GetWidgetFromName(TEXT("VFXPracticeSection")));
    auto* PracticePicker=Cast<UComboBoxString>(Panel->GetWidgetFromName(TEXT("PracticeFeelPicker")));
    auto* Increase=Cast<ULDCommandButton>(Panel->GetWidgetFromName(TEXT("PracticeFeelIncrease")));
    auto* Decrease=Cast<ULDCommandButton>(Panel->GetWidgetFromName(TEXT("PracticeFeelDecrease")));
    TestTrue(TEXT("Practice hit-feel controls remain in the practice section"),
        PracticeSection&&PracticePicker&&PracticeSection->HasChild(PracticePicker)&&Increase&&Decrease
        &&Panel->GetWidgetFromName(TEXT("PracticeFeelReset"))&&Panel->GetWidgetFromName(TEXT("PracticeFeelCopy")));
    if(Increase&&Decrease)
    {
        const float BeforeFeel=LDHitFeel::Value(0);
        Increase->OnClicked.Broadcast();
        TestTrue(TEXT("The practice button changes local hit feel"),LDHitFeel::Value(0)>BeforeFeel);
        Decrease->OnClicked.Broadcast();
        TestTrue(TEXT("The original local hit feel can be restored"),FMath::IsNearlyEqual(LDHitFeel::Value(0),BeforeFeel));
    }
    TSharedPtr<const FLDDemoContentSnapshot> Snapshot;
    if(!LDTestApprovedFixture::Read(*this,Snapshot)){return false;}
    LDTestApprovedDisplay::FScopedTable ApprovedTable;if(!ApprovedTable.RegisterApproved(*this,Snapshot->Get())){return false;}
    const FLDResearchBuild Original=LDResearch::Capture(LDProgression::StartBuild(Snapshot->Get()),FLDProgressionState());
    FLDResearchBuild Draft=Original,TooMany=Original;
    TooMany.Cards.SetNum(LDResearch::MaxCards+1);
    FString DraftError;
    TestTrue(TEXT("An oversized sampled library leaves the existing draft intact and reports why"),
        !LDDevPanel::CaptureDraft(TooMany,Draft,DraftError)&&LDResearch::SameBuild(Draft,Original)&&!DraftError.IsEmpty());
    TestTrue(TEXT("A valid sampled build replaces the draft"),
        LDDevPanel::CaptureDraft(Original,Draft,DraftError)&&LDResearch::SameBuild(Draft,Original)&&DraftError.IsEmpty());
    Panel->Present(nullptr,nullptr,&Snapshot->Get(),false);
    auto* CardTarget=Cast<UComboBoxString>(Panel->GetWidgetFromName(TEXT("ResearchCardTarget")));
    auto* CardElement=Cast<UComboBoxString>(Panel->GetWidgetFromName(TEXT("ResearchCardElement")));
    auto* AddCard=Cast<ULDCommandButton>(Panel->GetWidgetFromName(TEXT("ResearchAddCard")));
    auto* RemoveCard=Cast<ULDCommandButton>(Panel->GetWidgetFromName(TEXT("ResearchRemoveCard0")));
    auto* CardPage=Cast<UTextBlock>(Panel->GetWidgetFromName(TEXT("ResearchCardPage")));
    if(TestTrue(TEXT("The library editing controls exist"),CardTarget&&CardElement&&AddCard&&RemoveCard&&CardPage))
    {
        CardTarget->SetSelectedIndex(0);CardElement->SetSelectedIndex(1);
        AddCard->OnClicked.Broadcast();
        TestTrue(TEXT("Adding to the library with an element selected keeps an editable card"),CardPage->GetText().ToString().Contains(TEXT("1 张")));
        RemoveCard->OnClicked.Broadcast();
        TestTrue(TEXT("The library card can be removed without discarding the draft"),CardPage->GetText().ToString().Contains(TEXT("0 张")));
    }
    TArray<UWidget*> WorkbenchWidgets;Panel->WidgetTree->GetAllWidgets(WorkbenchWidgets);
    TestFalse(TEXT("The workbench does not hide tools in a scrolling button list"),
        WorkbenchWidgets.ContainsByPredicate([](const UWidget* W){return W->IsA<UScrollBox>();}));
    for(int32 I=0;I<6;++I)
    {
        const auto* Tab=Panel->GetWidgetFromName(FName(*FString::Printf(TEXT("ResearchTab%d"),I)));
        TestNotNull(TEXT("Each research workflow has a direct tab"),Tab);
        Panel->ShowPage(I);
    }
    TArray<UComboBoxString*> Pickers;
    for(const FName Name : {FName(TEXT("VFXTestSkillPicker")),FName(TEXT("VFXTestCardPicker"))})
    {
        auto* Picker=Cast<UComboBoxString>(Panel->GetWidgetFromName(Name));
        if(!TestNotNull(TEXT("The production test picker exists"),Picker)){return false;}
        Picker->AddOption(TEXT("第一项"));Picker->AddOption(TEXT("第二项"));
        Picker->SetSelectedOption(TEXT("第一项"));
        Pickers.Add(Picker);
    }
    CollectGarbage(RF_NoFlags,true);
    Panel->OpenPanel();
    Menu->SlatePrepass(1.f);
    for(UComboBoxString* Picker : Pickers)
    {
        const TSharedRef<SWidget> Control=Picker->TakeWidget();
        Control->SlatePrepass(1.f);
        TestTrue(TEXT("The selected label has a measured width after GC"),Control->GetDesiredSize().X>0.f);
        Picker->SetSelectedOption(TEXT("第二项"));
        Control->SlatePrepass(1.f);
        TestEqual(TEXT("The reopened picker can change selection"),Picker->GetSelectedOption(),FString(TEXT("第二项")));
    }
    return true;
}
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FLDHUDIconsTest,"Lockdown.Rules.HUDIcons",EAutomationTestFlags::EditorContext|EAutomationTestFlags::EngineFilter)
bool FLDHUDIconsTest::RunTest(const FString& Parameters)
{
    // #85: every icon the HUD and the growth panel draw is an imported texture: each active, stat and status of the approved
    // catalog (only the character and the creatures have no icon square), plus the dash and the two recoveries, which have no
    // display row.
    TestTrue(TEXT("Icon packages live in the cooked UI icon folder"),LDUIIcons::PackageFor(TEXT("icon_root"))==TEXT("/Game/Lockdown/Art/UI/Icons/T_icon_root"));
    TestTrue(TEXT("A malformed icon id maps to no package"),LDUIIcons::PackageFor(TEXT("root")).IsEmpty()&&LDUIIcons::PackageFor(TEXT("icon_../x")).IsEmpty()
        &&LDUIIcons::PackageFor(TEXT("icon_Root")).IsEmpty());
    TSharedPtr<const FLDDemoContentSnapshot> Snapshot;
    if(!LDTestApprovedFixture::Read(*this,Snapshot)){return false;}
    const FLDDemoContentDefinitions& Content=Snapshot->Get();
    TSet<FString> NoSquare{Content.Character.Id};
    for(const FLDDemoMonsterDefinition& Monster:Content.Monsters){NoSquare.Add(Monster.Id);}
    TArray<FString> Needed{LDUIIcons::Dash,LDUIIcons::OutOfCombatRegen,LDUIIcons::DormRegen};
    for(const FLDDemoDisplayDefinition& Display:Content.Display){if(!NoSquare.Contains(Display.Id)){Needed.Add(Display.IconId);}}
    for(uint8 Element=1;Element<=5;++Element){Needed.Add(LDUIIcons::ElementIcon(Element));}
    // The hotspots have no display row: each library hotspot draws icon_<its stable id> (the vote cards, the result strip, the
    // score bug's badge and the stage card), one distinct icon each.
    {
        TSet<FString> HotIcons;
        for(int32 Number=1;Number<=LDPacing::DailyModifiers;++Number)
        {
            const ELDDailyModifier Modifier=ELDDailyModifier(Number);
            const FString IconId=LDUIIcons::DailyIcon(Modifier);
            TestTrue(FString::Printf(TEXT("Hotspot %d has an icon exactly when it is in the library"),Number),(!IconId.IsEmpty())==LDPacing::DailyLive(Modifier));
            if(IconId.IsEmpty()){continue;}
            TestTrue(FString::Printf(TEXT("%s is a well-formed icon id"),*IconId),!LDUIIcons::PackageFor(IconId).IsEmpty());
            HotIcons.Add(IconId);Needed.Add(IconId);
        }
        TestEqual(TEXT("Every library hotspot has its own icon"),HotIcons.Num(),LDPacing::DailyLibrary);
        TestEqualSensitive(TEXT("A hotspot's icon is icon_ and its stable id"),LDUIIcons::DailyIcon(ELDDailyModifier::AirdropRain),FString(TEXT("icon_dm_airdrop")));
        TestTrue(TEXT("No hotspot has no icon"),LDUIIcons::DailyIcon(ELDDailyModifier::None).IsEmpty());
    }
    TestTrue(TEXT("The catalog lists actives, stats and statuses"),Needed.Num()>3+Content.Abilities.Num()+Content.Stats.Num());
    for(const FString& IconId:Needed)
    {
        const UTexture2D* Texture=LDUIIcons::Find(IconId);
        TestTrue(FString::Printf(TEXT("%s is an imported icon texture"),*IconId),Texture!=nullptr);
    }
    TestTrue(TEXT("Per-slot delivery ids share the four delivery icon packages"),
        LDUIIcons::PackageFor(TEXT("icon_craft_q_ground"))==TEXT("/Game/Lockdown/Art/UI/Icons/T_icon_craft_ground")
        &&LDUIIcons::PackageFor(TEXT("icon_craft_w_directional"))==TEXT("/Game/Lockdown/Art/UI/Icons/T_icon_craft_directional")
        &&LDUIIcons::PackageFor(TEXT("icon_craft_e_targeted"))==TEXT("/Game/Lockdown/Art/UI/Icons/T_icon_craft_targeted")
        &&LDUIIcons::PackageFor(TEXT("icon_craft_q_self"))==TEXT("/Game/Lockdown/Art/UI/Icons/T_icon_craft_self"));
    // A missing one is a visible, logged content error rather than a blank square.
    // A fresh id per run: each id is reported once per process.
    const FString Unknown=TEXT("icon_hud_rules_fixture_missing_")+FGuid::NewGuid().ToString(EGuidFormats::Digits).ToLower();
    AddExpectedMessage(TEXT("LD_UI_ICON_MISSING '")+Unknown+TEXT("'"),ELogVerbosity::Error,EAutomationExpectedMessageFlags::Contains,1,false);
    TestNull(TEXT("An id without an imported texture finds nothing"),LDUIIcons::Find(Unknown));
    TestNull(TEXT("A second lookup still finds nothing and logs no more"),LDUIIcons::Find(Unknown));
    return true;
}
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FLDHUDTermsGlossaryTest,"Lockdown.Rules.HUDTermsGlossary",EAutomationTestFlags::EditorContext|EAutomationTestFlags::EngineFilter)
bool FLDHUDTermsGlossaryTest::RunTest(const FString& Parameters)
{
    // #111: system text names a few statuses directly; those glossary copies must be the approved catalog's display names.
    TMap<FString,FString> Names;
    if(!LDTestApprovedDisplay::Names(*this,Names)){return false;}
    const TPair<const TCHAR*,const TCHAR*> Shared[]={{TEXT("shield"),LDTerms::Shield},{TEXT("root"),LDTerms::Root},{TEXT("slow"),LDTerms::Slow},
        {TEXT("taunt"),LDTerms::Taunt},{TEXT("disarm"),LDTerms::Disarm},{TEXT("stun"),LDTerms::Stun},
        {TEXT("respawn_protection"),LDTerms::RespawnProtection},
        // #147 keywords: silence and burn are statuses of their own; breach is the shared resistance shred (exposed).
        {TEXT("silence"),LDTerms::Silence},{TEXT("burn"),LDTerms::Burn},{TEXT("exposed"),LDTerms::Breach}};
    for(const TPair<const TCHAR*,const TCHAR*>& Pair:Shared)
    {
        const FString* Name=Names.Find(Pair.Key);
        TestTrue(FString::Printf(TEXT("The glossary's %s is the approved display name"),Pair.Key),Name&&Name->Equals(Pair.Value,ESearchCase::CaseSensitive));
    }
    // Every system term is filled, distinct from the others and never an entry name, so it cannot read as a skill or creature.
    const TCHAR* const Terms[]={LDTerms::Health,LDTerms::Momentum,LDTerms::AttackDamage,LDTerms::AbilityPower,LDTerms::Resist,
        LDTerms::AttackSpeed,LDTerms::MoveSpeed,LDTerms::Crit,LDTerms::Haste,LDTerms::Damage,
        LDTerms::Experience,LDTerms::BasicAttack,LDTerms::Dash,LDTerms::CapturePoint,LDTerms::CampLow,LDTerms::CampHigh,
        LDTerms::Dead,LDTerms::RespawnWait,LDTerms::Choice,LDTerms::Winner,LDTerms::UnknownVictim};
    TSet<FString> Seen;TArray<FString> EntryNames;Names.GenerateValueArray(EntryNames);
    for(const TCHAR* Term:Terms)
    {
        const FString Value(Term);
        bool bDuplicate=false;Seen.Add(Value,&bDuplicate);
        TestTrue(FString::Printf(TEXT("System term %s is filled, unique and no entry name"),Term),!Value.IsEmpty()&&!bDuplicate&&!EntryNames.Contains(Value));
    }
    // The front page and the crowning tell one story: the capture point decides the winner title.
    TestTrue(TEXT("The title names the winner title"),FString(LDTerms::Title).Contains(LDTerms::Winner));
    TestTrue(TEXT("A kill line keeps both names in order"),LDTerms::KillLine(TEXT("甲"),TEXT("乙")).StartsWith(TEXT("甲 "))&&LDTerms::KillLine(TEXT("甲"),TEXT("乙")).Contains(TEXT(" 乙 ")));
    return true;
}
#endif

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FLDHUDAttributeViewTest,"Lockdown.Rules.HUDAttributeView",EAutomationTestFlags::EditorContext|EAutomationTestFlags::EngineFilter)
bool FLDHUDAttributeViewTest::RunTest(const FString& Parameters)
{
    // The HUD attribute view lists each projected attribute once, except what the health and momentum bars already show.
    using A=ELDProjectedAttribute;
    const TArray<uint8> Order=LDHUD::AttributeViewOrder();
    for(const A Shown:{A::MaxHP,A::HPRegen,A::MomentumRegen})
    {TestFalse(TEXT("The bars' maxima and regenerations are not repeated"),Order.Contains(uint8(Shown)));}
    TestEqual(TEXT("Every other projected attribute is listed"),Order.Num(),int32(A::Count)-3);
    TSet<FString> Glyphs;
    for(const uint8 Attribute:Order)
    {
        FLDCombatAttributeRowView Probe;Probe.Attribute=Attribute;
        Glyphs.Add(LDHUD::AttributeRow(Probe).Glyph);
    }
    TestEqual(TEXT("Each listed attribute has its own icon glyph"),Glyphs.Num(),Order.Num());
    // The entry shows the final value alone; the popup keeps the unit, the clamp note and the sources.
    FLDCombatAttributeRowView Speed;Speed.Attribute=uint8(A::AttackSpeed);Speed.Final.Numerator=5;Speed.Final.Denominator=4;Speed.bClamped=true;
    const LDHUD::FAttributeRowView Row=LDHUD::AttributeRow(Speed);
    TestEqualSensitive(TEXT("Attack speed reads as whole attacks per minute, without a unit in the entry"),Row.Value,FString(TEXT("75")));
    TestTrue(TEXT("The popup line keeps the unit and the clamp"),Row.Final.StartsWith(TEXT("75 次/分钟"))&&Row.Final.Contains(TEXT("上下限")));
    FLDCombatAttributeRowView SlowSpeed;SlowSpeed.Attribute=uint8(A::AttackSpeed);SlowSpeed.Final.Numerator=9;SlowSpeed.Final.Denominator=10;
    TestEqualSensitive(TEXT("0.9 attacks per second reads as 54"),LDHUD::AttributeRow(SlowSpeed).Value,FString(TEXT("54")));
    FLDCombatAttributeRowView Move;Move.Attribute=uint8(A::MoveSpeed);Move.Final.Numerator=300;Move.Final.Denominator=1;
    TestEqualSensitive(TEXT("Move speed reads in metres per second"),LDHUD::AttributeRow(Move).Final,FString(TEXT("3 米/秒")));
    FLDCombatAttributeRowView Haste;Haste.Attribute=uint8(A::CooldownHaste);Haste.Final.Numerator=30;Haste.Final.Denominator=1;
    // The cut is LDTactical::CooldownDurationMs at the catalog's haste scale (100 here: haste H cuts H / (100 + H)).
    FLDDemoContentDefinitions Scale;Scale.Formulas.HasteScaleP2=10000;
    const LDHUD::FAttributeRowView HasteRow=LDHUD::AttributeRow(Haste,&Scale);
    TestEqualSensitive(TEXT("Haste 30 reads as a 23% cooldown reduction"),HasteRow.Value,FString(TEXT("23%")));
    TestTrue(TEXT("The haste popup keeps the haste points"),HasteRow.Final.Contains(TEXT("23%"))&&HasteRow.Final.Contains(TEXT("30")));
    TestEqualSensitive(TEXT("Without the catalog the haste entry shows its points alone"),LDHUD::AttributeRow(Haste).Value,LDHUD::AttributeRow(Haste).Final);
    FLDCombatAttributeRowView NoHaste;NoHaste.Attribute=uint8(A::CooldownHaste);NoHaste.Final.Denominator=1;
    TestEqualSensitive(TEXT("No haste reads as 0%"),LDHUD::AttributeRow(NoHaste,&Scale).Value,FString(TEXT("0%")));
    FLDCombatAttributeRowView Crit;Crit.Attribute=uint8(A::CritChance);Crit.Final.Numerator=1;Crit.Final.Denominator=4;
    TestEqualSensitive(TEXT("A ratio reads as a percentage"),LDHUD::AttributeRow(Crit).Value,FString(TEXT("25%")));
    return true;
}

// UI-01 (mock B3): the in-match menu card and Settings keep the play corners and the world labels.
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FLDHUDMenuCoverTest,"Lockdown.Rules.HUDMenuCover",EAutomationTestFlags::EditorContext|EAutomationTestFlags::EngineFilter)
bool FLDHUDMenuCoverTest::RunTest(const FString&)
{
    const LDHUD::FMenuCover NoCover=LDHUD::MenuCover(false,false);
    TestTrue(TEXT("Nothing open covers nothing"),NoCover.bPlayHud&&NoCover.bWorldLabels&&NoCover.bCentreLayers&&NoCover.bResult);
    const LDHUD::FMenuCover MenuCard=LDHUD::MenuCover(false,true);
    TestTrue(TEXT("The menu card keeps the play corners and the world labels"),MenuCard.bPlayHud&&MenuCard.bWorldLabels);
    TestTrue(TEXT("The menu card clears the centre layers and the result screen"),!MenuCard.bCentreLayers&&!MenuCard.bResult);
    for(const bool bMenu:{false,true})
    {
        const LDHUD::FMenuCover FullCover=LDHUD::MenuCover(true,bMenu);
        TestTrue(TEXT("Settings keeps the play corners and the world labels, and clears the centre and the result"),
            FullCover.bPlayHud&&FullCover.bWorldLabels&&!FullCover.bCentreLayers&&!FullCover.bResult);
    }
    const LDHUD::FMenuCover Bumper=LDHUD::MenuCover(false,false,true);
    TestTrue(TEXT("The match-start bumper holds back the whole play HUD and the world labels"),
        !Bumper.bPlayHud&&!Bumper.bWorldLabels&&!Bumper.bCentreLayers);
    return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FLDHUDReadModelGateTest,"Lockdown.Rules.HUDReadModelGate",EAutomationTestFlags::EditorContext|EAutomationTestFlags::EngineFilter)
bool FLDHUDReadModelGateTest::RunTest(const FString&)
{
    // The clock bucket steps every 1/ReadModelClockHz real seconds while timed text shows, and is absent otherwise.
    TestEqual(TEXT("Nothing timed has no clock bucket"),LDHUD::ReadModelClock(12.34,false),int64(-1));
    TestEqual(TEXT("The bucket is the tenth of a second"),LDHUD::ReadModelClock(12.34,true),int64(123));
    TestEqual(TEXT("The bucket holds within its tenth"),LDHUD::ReadModelClock(12.399,true),int64(123));
    TestEqual(TEXT("The bucket turns at the next tenth"),LDHUD::ReadModelClock(12.4,true),int64(124));
    // A step ring moves visibly between clock buckets only over a short step; an unknown step has no ring.
    TestTrue(TEXT("A short step's ring needs every sample"),LDHUD::ReadModelRingMoves(1000,1000+LDHUD::ReadModelSmoothRingMs-1));
    TestFalse(TEXT("A long step's ring follows the clock bucket"),LDHUD::ReadModelRingMoves(1000,1000+LDHUD::ReadModelSmoothRingMs));
    TestFalse(TEXT("An unknown step has no ring to move"),LDHUD::ReadModelRingMoves(1000,1000));

    LDHUD::FReadModelGate Gate;LDHUD::FReadModelKey Key;
    TestTrue(TEXT("The first sample builds"),Gate.ShouldRebuild(Key));
    Gate.Rebuilt(Key,false);
    TestTrue(TEXT("The first build settles once"),Gate.ShouldRebuild(Key));
    Gate.Rebuilt(Key,false);
    TestFalse(TEXT("An unchanged key with nothing moving skips the rebuild"),Gate.ShouldRebuild(Key));

    // Every input field rebuilds on its own, and each change is followed by one settling rebuild.
    const auto Changes=[](LDHUD::FReadModelKey& K,int32 Field)
    {
        switch(Field)
        {
        case 0:++K.Views;break;case 1:++K.Local;break;case 2:++K.CombatReceipts;break;case 3:++K.Feedback;break;
        case 4:++K.Frame;break;case 5:K.Interaction+=.5;break;case 6:K.Pointer.X+=1;break;case 7:K.Viewport.Y+=1;break;
        case 8:K.TextScale+=.1f;break;default:K.Flags^=uint64(1)<<Field;break;
        }
    };
    for(int32 Field=0;Field<12;++Field)
    {
        Changes(Key,Field);
        TestTrue(FString::Printf(TEXT("Input %d changed: rebuild"),Field),Gate.ShouldRebuild(Key));
        Gate.Rebuilt(Key,false);
        TestTrue(FString::Printf(TEXT("Input %d changed: one settling rebuild"),Field),Gate.ShouldRebuild(Key));
        Gate.Rebuilt(Key,false);
        TestFalse(FString::Printf(TEXT("Input %d settled: skip"),Field),Gate.ShouldRebuild(Key));
    }

    // A clock tick alone rebuilds once, without a settling rebuild.
    Key.Clock=LDHUD::ReadModelClock(5.,true);
    TestTrue(TEXT("A new clock bucket rebuilds"),Gate.ShouldRebuild(Key));
    Gate.Rebuilt(Key,false);
    TestFalse(TEXT("A clock tick needs no settling rebuild"),Gate.ShouldRebuild(Key));
    Key.Clock=LDHUD::ReadModelClock(5.05,true);
    TestFalse(TEXT("The same tenth does not rebuild"),Gate.ShouldRebuild(Key));

    // A live build (something moves with time) rebuilds every sample until a build has nothing moving.
    ++Key.Views;Gate.Rebuilt(Key,true);
    TestTrue(TEXT("After a live build the next sample rebuilds"),Gate.ShouldRebuild(Key));
    Gate.Rebuilt(Key,true);
    TestTrue(TEXT("A live build keeps rebuilding with an unchanged key"),Gate.ShouldRebuild(Key));
    Gate.Rebuilt(Key,false);
    TestFalse(TEXT("A still build stops the per-sample rebuild"),Gate.ShouldRebuild(Key));

    // The slot pass may run alone only on a sample whose sole reason to rebuild is the last build being live: never after an
    // input change (its settling build is full), a new clock bucket, or a still build.
    TestFalse(TEXT("After a still build no sample is live-only"),Gate.OnlyLive(Key));
    ++Key.Views;
    TestFalse(TEXT("A changed input is no live-only sample"),Gate.OnlyLive(Key));
    Gate.Rebuilt(Key,true);
    TestFalse(TEXT("The settling build after an input change is no live-only sample"),Gate.OnlyLive(Key));
    Gate.Rebuilt(Key,true);
    TestTrue(TEXT("A live build with the key unchanged is followed by a live-only sample"),Gate.OnlyLive(Key)&&Gate.ShouldRebuild(Key));
    Key.Clock=LDHUD::ReadModelClock(6.,true);
    TestFalse(TEXT("A new clock bucket builds in full"),Gate.OnlyLive(Key));
    Gate.Rebuilt(Key,true);
    TestTrue(TEXT("Within the bucket it is live-only again"),Gate.OnlyLive(Key));
    Key.Pointer.X+=3;
    TestFalse(TEXT("A pointer moved over the HUD builds in full"),Gate.OnlyLive(Key));
    return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FLDHUDFlowSmoothnessTest,"Lockdown.Rules.HUDFlowSmoothness",EAutomationTestFlags::EditorContext|EAutomationTestFlags::EngineFilter)
bool FLDHUDFlowSmoothnessTest::RunTest(const FString&)
{
    TSharedPtr<const FLDDemoContentSnapshot> Catalog;
    if(!LDTestApprovedFixture::Read(*this,Catalog)){return false;}
    const FLDDemoContentDefinitions& Content=Catalog->Get();
    // The rule fixture registers no display text: the stat hover names stats by their stable ids and reports each id once
    // per process. A probe id no other test reads makes the report occur whatever the test order.
    AddExpectedMessage(TEXT("LD_HUD_DISPLAY_TEXT_MISSING"),ELogVerbosity::Error,EAutomationExpectedMessageFlags::Contains,0,false);
    {FString ProbeText;LDHUD::ContentText(&Content,TEXT("hud_flow_smoothness_probe"),false,ProbeText);}

    // 1) Minimap spawn badge hit-testing (#331 §1.3), OwnFootZ camera frustum plane (#329 §2.4), and semantic blocker overlay (#329 §2.2).
    {
        const FBox2D Ground(FVector2D(-5000,-5000),FVector2D(5000,5000));
        const LDMinimap::FView View=LDMinimap::MakeView(ELDMinimapOrientation::North,Ground,FVector2D(260,260),0.,false,0.);
        const TArray<FVector> Candidates={FVector(-3000,-3000,0),FVector(0,0,0),FVector(3200,2800,0)};
        const FVector2D Spot1=LDMinimap::ToFrame(View,Candidates[1]);
        TestEqual(TEXT("Click within 22px hits spawn candidate 1"),
            LDMinimap::HitSpawnCandidate(View,Spot1+FVector2D(15.,12.),Candidates),1);
        TestEqual(TEXT("Click beyond 22px misses spawn badges"),
            LDMinimap::HitSpawnCandidate(View,Spot1+FVector2D(21.,12.),Candidates),INDEX_NONE);
        const TArray<FVector> Close={Candidates[0],Candidates[1],Candidates[2],FVector(10,0,0),FVector(10,5,0)};
        const auto Badges=LDMinimap::SpawnBadgeCentres(View,Close);
        for(int32 I=0;I<Badges.Num();++I)
        {
            TestEqual(TEXT("Each separated spawn badge selects its own anchor"),LDMinimap::HitSpawnCandidate(View,Badges[I],Close),I);
            for(int32 J=0;J<I;++J)
            {TestTrue(TEXT("Nearby route badges remain distinct"),FVector2D::Distance(Badges[I],Badges[J])>2.*LDMinimap::SpawnBadgeRadius);}
        }
        // The hover tag names the nearest mark whose radius reaches the pointer; on a tie the later (drawn on top) one.
        const TArray<FVector2f> Centres={FVector2f(50.f,50.f),FVector2f(60.f,50.f),FVector2f(50.f,50.f)};
        const TArray<float> Radii={8.f,8.f,8.f};
        TestEqual(TEXT("A hover names the nearest mark"),LDMinimap::HoveredMark(Centres,Radii,FVector2D(58.,50.)),1);
        TestEqual(TEXT("Marks on one spot: the one drawn last"),LDMinimap::HoveredMark(Centres,Radii,FVector2D(51.,50.)),2);
        TestEqual(TEXT("A blocking reason beats the active goal and a closer ordinary mark"),
            LDMinimap::HoveredMark(Centres,Radii,FVector2D(51.,50.),{2,0,1}),0);
        TestEqual(TEXT("Beyond every radius names nothing"),LDMinimap::HoveredMark(Centres,Radii,FVector2D(90.,50.)),INDEX_NONE);

        const FVector HighGroundFoot(1200.,-800.,450.);
        const FVector CamDir=FRotator(-60.,-90.,0.).Vector();
        const FVector CamPos=HighGroundFoot-CamDir*2250.;
        FVector HitElevated=FVector::ZeroVector,HitZero=FVector::ZeroVector;
        TestTrue(TEXT("Minimap camera ray intersects Z = OwnFootZ (450 cm) with zero parallax shift"),
            LDMinimap::IntersectCameraPlane(CamPos,CamDir,HighGroundFoot.Z,HitElevated)
            &&FVector::Dist2D(HitElevated,HighGroundFoot)<1e-3);
        TestTrue(TEXT("Intersecting Z = 0 on 450 cm high ground would have introduced >200 cm parallax offset"),
            LDMinimap::IntersectCameraPlane(CamPos,CamDir,0.,HitZero)&&FVector::Dist2D(HitZero,HighGroundFoot)>200.);
        TestTrue(TEXT("Minimap blocker classifier distinguishes FullBlocker, LowBlocker and non-movement blockers"),
            LDMinimap::ClassifyBlocker(true,true)==LDMinimap::EBlockerOverlay::FullBlocker
            &&LDMinimap::ClassifyBlocker(true,false)==LDMinimap::EBlockerOverlay::LowBlocker
            &&LDMinimap::ClassifyBlocker(false,true)==LDMinimap::EBlockerOverlay::None
            &&LDMinimap::ClassifyBlocker(false,false)==LDMinimap::EBlockerOverlay::None);
    }

    // 3) Live stat hover delta, milestone progress, unlock notice and loss warning (APP_SPEC §7, authoritative LDAttributeProjection).
    if(!Content.StatsInDesignOrder().IsEmpty())
    {
        const FLDDemoStatDefinition* FirstStat=Content.StatsInDesignOrder()[0];
        const int32 T1=int32(Content.Parameters.Milestone.Tier1Points);
        const LDHUD::FStatHoverPreview UpToTier=LDHUD::StatHoverPreview(*FirstStat,T1-1,1,1,true,{},Content,Catalog.Get());
        TestTrue(TEXT("One point short of the first tier previews progress, the unlock and the attribute delta"),
            !UpToTier.AttributeLines.IsEmpty()&&UpToTier.Tier==0
            &&UpToTier.MilestoneProgress.Contains(FString::Printf(TEXT("%d/%d"),T1-1,T1))
            &&UpToTier.UnlockNotice.StartsWith(TEXT("将解锁"))&&!UpToTier.MilestoneRule.IsEmpty());

        const LDHUD::FStatHoverPreview LoseTier=LDHUD::StatHoverPreview(*FirstStat,T1,1,1,true,{},Content,Catalog.Get());
        TestTrue(TEXT("A refund below the threshold warns about losing the tier"),
            LoseTier.Tier==1&&LoseTier.bMilestoneLossWarning&&LoseTier.RefundWarning.Contains(TEXT("将失去")));
        const LDHUD::FStatHoverPreview Above=LDHUD::StatHoverPreview(*FirstStat,T1+1,1,1,true,{},Content,Catalog.Get());
        TestTrue(TEXT("A refund that keeps the threshold warns nothing"),Above.Tier==1&&!Above.bMilestoneLossWarning&&Above.UnlockNotice.IsEmpty());

        FLDMilestoneTiers Before,After;
        After.Tiers[int32(ELDMilestoneStat::Physique)]=2;
        After.Tiers[int32(ELDMilestoneStat::Agility)]=1;
        const TArray<FString> Notices=LDHUD::MilestoneUnlockNotices(Content.Parameters,Before,After);
        TestEqual(TEXT("One unlock line per tier gained"),Notices.Num(),3);
        TestTrue(TEXT("Losing tiers raises no unlock line"),LDHUD::MilestoneUnlockNotices(Content.Parameters,After,Before).IsEmpty());
        // FB-03: a tier lost is told in words, one line per tier, and gaining raises none.
        const TArray<FString> Lost=LDHUD::MilestoneLossNotices(After,Before);
        TestTrue(TEXT("One loss line per tier lost, naming the stat and tier"),Lost.Num()==3&&Lost[0].StartsWith(TEXT("失去 体格")));
        TestTrue(TEXT("Gaining tiers raises no loss line"),LDHUD::MilestoneLossNotices(Before,After).IsEmpty());
        // FB-04: a single-stat refund names what came back.
        TestTrue(TEXT("A stat refund names the points returned and held"),LDTerms::StatRefunded(2,5).StartsWith(TEXT("退点了"))
            &&LDTerms::StatRefunded(2,5).Contains(TEXT("2"))&&LDTerms::StatRefunded(2,5).Contains(TEXT("5")));
        // BD-03: a build card whose second copy changes no effect says so (judged by the craft merge itself).
        {
            bool bSaid=false;
            for(const FLDDemoCardDefinition& Card:Content.Cards)
            {
                if(Card.Form!=ELDCardForm::Build){continue;}
                for(const ELDDemoTargetMode Mode:{ELDDemoTargetMode::GroundPoint,ELDDemoTargetMode::DirectionProjectile,ELDDemoTargetMode::Unit,ELDDemoTargetMode::Self})
                {
                    bSaid|=LDWorkshop::CopyStackNote(Content,Mode,FName(*Card.Id),2).Contains(TEXT("技能效果不叠加，只多 1 点"));
                }
            }
            TestTrue(TEXT("Some build card's duplicate is named as adding nothing"),bSaid);
            TestTrue(TEXT("A single copy makes no stacking claim"),LDWorkshop::CopyStackNote(Content,ELDDemoTargetMode::Self,FName(*Content.Cards[0].Id),1).IsEmpty());
            // An element build card (it carries skill_element) says a second copy's element adds nothing.
            const FLDDemoCardDefinition* ElementCard=Content.Cards.FindByPredicate([](const FLDDemoCardDefinition& Card)
            {
                return Card.Form==ELDCardForm::Build&&Card.Effects.ContainsByPredicate([](const FLDDemoEffectDefinition& Effect)
                    {return Effect.GetOp()==ELDDemoEffectOp::SkillElement;});
            });
            if(TestNotNull(TEXT("The catalog has an element build card"),ElementCard))
            {
                const FString Note=LDWorkshop::CopyStackNote(Content,ELDDemoTargetMode::DirectionProjectile,FName(*ElementCard->Id),2);
                TestTrue(ElementCard->Id+TEXT(": a duplicate's element is named as not stacking: ")+Note,Note.Contains(TEXT("元素")));
            }
            // A card whose second copy leaves only some rows as they were names that part (a swap, a cleanse).
            for(const ELDDemoEffectOp Once:{ELDDemoEffectOp::Swap,ELDDemoEffectOp::Cleanse})
            {
                const FLDDemoCardDefinition* PartCard=Content.Cards.FindByPredicate([Once](const FLDDemoCardDefinition& Card)
                {
                    return Card.Form==ELDCardForm::Build&&Card.Effects.Num()>2&&Card.Effects.ContainsByPredicate([Once](const FLDDemoEffectDefinition& Effect)
                        {return Effect.GetOp()==Once;});
                });
                if(!TestNotNull(TEXT("The catalog has a build card with a present-once row beside others"),PartCard)){continue;}
                const TCHAR* Part=Once==ELDDemoEffectOp::Swap?TEXT("再装一份换位置不叠加"):TEXT("再装一份解控不叠加");
                bool bNamed=false;
                for(const ELDDemoTargetMode PartMode:{ELDDemoTargetMode::GroundPoint,ELDDemoTargetMode::DirectionProjectile,ELDDemoTargetMode::Unit,ELDDemoTargetMode::Self})
                {
                    bNamed|=LDWorkshop::CopyStackNote(Content,PartMode,FName(*PartCard->Id),2).Contains(Part);
                }
                TestTrue(PartCard->Id+TEXT(": a duplicate names the part that does not stack"),bNamed);
            }
        }
        // BD-04: the growth and takedown cards say whom they count (from their effect ops, as combat reads them).
        for(const FLDDemoCardDefinition& Card:Content.Cards)
        {
            const bool bPlayersOnly=Card.Effects.ContainsByPredicate([](const FLDDemoEffectDefinition& Effect)
                {const ELDDemoEffectOp Op=Effect.GetOp();return Op==ELDDemoEffectOp::SkillGrowth||Op==ELDDemoEffectOp::KillGrowth||Op==ELDDemoEffectOp::TakedownReset;});
            if(!bPlayersOnly){continue;}
            const TArray<FString> Notes=LDWorkshop::CardTargetNotes(Content,FName(*Card.Id));
            TestTrue(FString::Printf(TEXT("%s says it counts only players"),*Card.Id),Notes.ContainsByPredicate([](const FString& Note){return Note.Contains(TEXT("玩家"));}));
        }

        // CritChance from 0% adds probability points (0% -> >0%, never multiplying 0% * ratio = 0%).
        if(const FLDDemoStatDefinition* CritStat=Content.Stats.FindByPredicate([](const FLDDemoStatDefinition& S)
            {return S.PerPoint.ContainsByPredicate([](const FLDDemoStatBonus& B){return B.Stat==ELDDemoBonusStat::CritChanceBonusRatio;});}))
        {
            const LDHUD::FStatHoverPreview CritPreview=LDHUD::StatHoverPreview(*CritStat,0,1,1,false,{},Content,Catalog.Get());
            const bool bNonZeroCrit=CritPreview.AttributeLines.ContainsByPredicate([](const FString& Line)
                {return Line.Contains(TEXT("0% → "))&&!Line.Contains(TEXT("0% → 0%"));});
            TestTrue(TEXT("Authoritative stat hover projects 0% CritChance to positive probability gain"),bNonZeroCrit);
        }

        // MoveSpeed already at catalog cap clamps After to cap (+0 effective gain).
        if(const FLDDemoStatDefinition* MoveStat=Content.Stats.FindByPredicate([](const FLDDemoStatDefinition& S)
            {return S.PerPoint.ContainsByPredicate([](const FLDDemoStatBonus& B){return B.Stat==ELDDemoBonusStat::MoveSpeedBonusRatio;});}))
        {
            FLDProgressionView CappedProg;CappedProg.bValid=true;CappedProg.Generation=1;CappedProg.Life=1;CappedProg.Level=1;
            CappedProg.StatPoints={{FName(*MoveStat->Id),260}};
            const LDHUD::FStatHoverPreview CappedMove=LDHUD::StatHoverPreview(*MoveStat,260,1,1,false,{},Content,Catalog.Get(),&CappedProg);
            TestTrue(TEXT("MoveSpeed at catalog cap reports +0 effective gain"),
                CappedMove.DeltaSummary.Contains(TEXT("+0 "))||CappedMove.AttributeLines.ContainsByPredicate([](const FString& L){return L.Contains(TEXT("（+0"));}));
            // PV-02: a capped attribute says why it does not rise, never a bare +0.
            TestTrue(TEXT("A capped attribute's line names the cap"),
                CappedMove.AttributeLines.ContainsByPredicate([](const FString& L){return L.Contains(TEXT("（+0"))&&L.Contains(TEXT("上限"));}));
        }
    }

    // 4) Pasted host:port auto-split (ignoring 1-char typing), Rest Shop + Services library fit, reversible RestReady & colorblind (#331 §4).
    {
        FString Host,Port;
        TestTrue(TEXT("Valid pasted IPv4:Port splits cleanly"),
            LDDemoEntry::SplitPastedEndpoint(TEXT(" 192.168.1.20:7777 "),Host,Port)&&Host==TEXT("192.168.1.20")&&Port==TEXT("7777"));
        TestFalse(TEXT("Invalid port > 65535 is not split"),
            LDDemoEntry::SplitPastedEndpoint(TEXT("192.168.1.20:70000"),Host,Port));
        TestTrue(TEXT("Typing first port digit 7 after 192.168.1.20: is detected as a 1-char typing edit"),
            LDDemoEntry::IsSingleCharTypingEdit(TEXT("192.168.1.20:"),TEXT("192.168.1.20:7")));
        TestFalse(TEXT("Pasting full 192.168.1.20:7777 into empty or existing host is not a 1-char typing edit"),
            LDDemoEntry::IsSingleCharTypingEdit(TEXT(""),TEXT("192.168.1.20:7777"))
            ||LDDemoEntry::IsSingleCharTypingEdit(TEXT("127.0.0.1"),TEXT("10.0.0.2:80")));

        TestTrue(TEXT("Withdrawn rest ready adds no line: the button already says so"),
            LDHUD::RestReadyText(ELDRestReadyResult::Withdrawn).IsEmpty());

        FLDResultView Res;Res.Generation=1;Res.ResultId=FGuid(9,9,9,9);
        FLDDamageSummaryView Sum;Sum.Match=1;Sum.ResultId=Res.ResultId;
        FLDDamageLine L0;L0.Source.Kind=ELDCombatSourceKind::Basic;L0.DamageP2=7000;
        FLDDamageLine L1;L1.Source.Kind=ELDCombatSourceKind::Innate;L1.DamageP2=3000;
        Sum.Lines={L0,L1};
        const LDHUD::FDamageListView DmgView=LDHUD::DamageSummary(Sum,Res,&Content);
        TestTrue(TEXT("Result damage summary exposes structured share bars"),
            DmgView.bAvailable&&DmgView.Shares.Num()==2&&FMath::IsNearlyEqual(DmgView.Shares[0].Share,.7f,.01f));

        // 5) ULDStatBar batch ordering & >255 refund chunking:
        //    (a) Refunds dispatch BEFORE allocations funded by those refunds when UnspentPoints == 0;
        //    (b) Refund of 260 points splits into 255 + 5 across acknowledged revisions instead of narrowing uint8(260) == 4.
        UWorld* StatWorld=UWorld::CreateWorld(EWorldType::Game,false);
        if(TestNotNull(TEXT("StatBar test world created"),StatWorld))
        {
            ON_SCOPE_EXIT{StatWorld->DestroyWorld(false);};
            ULDStatBar* Bar=NewObject<ULDStatBar>(StatWorld);
            Bar->Initialize();
            const TSharedRef<SWidget> BarSlate=Bar->TakeWidget();
            (void)BarSlate;
            const TArray<const FLDDemoStatDefinition*> StatOrder=Content.StatsInDesignOrder();
            if(StatOrder.Num()>=2)
            {
                TArray<FLDBuildCommand> Dispatched;
                uint64 NextReq=1;
                Bar->PeekRequestId=[&]()->uint64{return Bar->HasPendingRequest()?0:NextReq;};
                Bar->SubmitBuild=[&](const FLDBuildCommand& Cmd,ELDGrowthReason& OutReason)->uint64
                {
                    OutReason=ELDGrowthReason::None;
                    Dispatched.Add(Cmd);
                    return NextReq++;
                };
                auto MakeProg=[&](uint64 Rev,int64 Unspent,int32 S0,int32 S1)
                {
                    FLDProgressionView V;V.bValid=true;V.Generation=1;V.Life=1;V.Level=5;V.BuildRevision=Rev;V.UnspentPoints=Unspent;
                    for(int32 I=0;I<StatOrder.Num();++I)
                    {
                        V.StatPoints.Add({FName(*StatOrder[I]->Id),I==0?S0:I==1?S1:0});
                    }
                    return V;
                };
                auto AckLast=[&](uint64 NewRev,const FLDProgressionView& Updated)
                {
                    FLDSubmitResult Ack;
                    Ack.Generation=1;Ack.Family=ELDGrowthFamily::Build;Ack.RequestId=NextReq-1;
                    Ack.Status=ELDAdmissionStatus::Final;Ack.bHasBuildReceipt=true;
                    Ack.BuildReceipt.Header.Generation=1;Ack.BuildReceipt.Header.OriginalLife=1;Ack.BuildReceipt.Header.RequestId=Ack.RequestId;
                    Ack.BuildReceipt.Header.Outcome=ELDReceiptOutcome::Applied;
                    Ack.BuildReceipt.Header.Revisions.bHasBuild=true;Ack.BuildReceipt.Header.Revisions.BuildRevision=NewRev;
                    Bar->HandleSubmit(Ack);
                    Bar->Present(&Updated,1,1,LDProgression::EMatchStage::Rest,ELDLifePhase::Alive,&Content,{},true,Catalog.Get());
                };

                // Case (a): Unspent == 0, S0 == 2, S1 == 0. First click allocates nothing yet; hold request id = 0 while staging
                // Refund(0, 2) + Allocate(1, 2) together, then FlushNow -> Respec goes FIRST, AllocatePoints goes SECOND after ack!
                FLDProgressionView V0=MakeProg(10,0,2,0);
                Bar->Present(&V0,1,1,LDProgression::EMatchStage::Rest,ELDLifePhase::Alive,&Content,{},true,Catalog.Get());
                Bar->PeekRequestId=[]()->uint64{return 0;}; // hold coalescing window so both queue together
                TestTrue(TEXT("Refund 2 points on stat 0 queued"),Bar->Refund(0,2));
                TestTrue(TEXT("Allocate 2 points on stat 1 funded by pending refund queued"),Bar->Allocate(1,2));
                {
                    // Refund confirms judge these points: the queued changes are in, the server view is not yet.
                    const FLDProgressionView Effective=Bar->EffectiveView();
                    TestTrue(TEXT("The effective view carries queued refunds and allocations"),
                        LDHUD::StatPointsOf(Effective,FName(*StatOrder[0]->Id))==0&&LDHUD::StatPointsOf(Effective,FName(*StatOrder[1]->Id))==2);
                }
                Bar->PeekRequestId=[&]()->uint64{return Bar->HasPendingRequest()?0:NextReq;};
                Bar->FlushNow();
                if(TestEqual(TEXT("First dispatched command is Respec alone"),Dispatched.Num(),1))
                {
                    TestTrue(TEXT("Refunds dispatch before allocations"),
                        Dispatched[0].Kind==ELDBuildCommandKind::Respec&&Dispatched[0].PointCounts[0]==2&&Dispatched[0].PointCounts[1]==0);
                    AckLast(11,MakeProg(11,2,0,0));
                    if(TestEqual(TEXT("Allocation funded by refund dispatches automatically on revision ack"),Dispatched.Num(),2))
                    {
                        TestTrue(TEXT("Second command allocates the 2 funded points"),
                            Dispatched[1].Kind==ELDBuildCommandKind::AllocatePoints&&Dispatched[1].PointCounts[1]==2);
                    }
                    AckLast(12,MakeProg(12,0,0,2));
                }

                // Case (b): S0 == 260 (> 255). Refund(0, 260) sends 255 in batch 1 and retains 5 for batch 2 after ack.
                Dispatched.Reset();
                FLDProgressionView V260=MakeProg(20,0,260,0);
                Bar->Present(&V260,1,1,LDProgression::EMatchStage::Rest,ELDLifePhase::Alive,&Content,{},true,Catalog.Get());
                TestTrue(TEXT("Refund 260 points accepted"),Bar->Refund(0,260));
                if(TestEqual(TEXT("First chunk of >255 refund sent"),Dispatched.Num(),1))
                {
                    TestTrue(TEXT("First chunk caps at 255 instead of narrowing 260 -> 4"),
                        Dispatched[0].Kind==ELDBuildCommandKind::Respec&&Dispatched[0].PointCounts[0]==255);
                    TestEqual(TEXT("Optimistic effective points stay at 0 while remainder waits"),Bar->EffectivePoints(0),0);
                    AckLast(21,MakeProg(21,255,5,0));
                    if(TestEqual(TEXT("Remaining 5-point refund chunk dispatches after ack"),Dispatched.Num(),2))
                    {
                        TestTrue(TEXT("Second chunk sends exact remainder 5"),
                            Dispatched[1].Kind==ELDBuildCommandKind::Respec&&Dispatched[1].PointCounts[0]==5);
                    }
                }
            }
        }

        // INPUT-05 UI: Controlled and phase-locked action slots display specific short badges ("定身", "沉默", "眩晕", "禁").
        {
            FLDCombatStatusView RootSt;RootSt.StatusId=uint8(ELDDemoStatusId::Root);RootSt.ControlBlocks=uint8(ELDCombatControlBlock::Displacement);
            FLDCombatStatusView SilSt;SilSt.StatusId=uint8(ELDDemoStatusId::Silence);SilSt.ControlBlocks=uint8(ELDCombatControlBlock::Cast);
            FLDCombatStatusView StunSt;StunSt.StatusId=uint8(ELDDemoStatusId::Stun);StunSt.ControlBlocks=uint8(ELDCombatControlBlock::Cast)|uint8(ELDCombatControlBlock::Displacement);
            const TArray<FLDCombatStatusView> RootAndSil{RootSt,SilSt};
            TestEqual(TEXT("Root status produces 定身 badge for displacement slots"),
                LDHUD::ControlStatusBadge(RootAndSil,uint8(ELDCombatControlBlock::Displacement)),FString(TEXT("定身")));
            TestEqual(TEXT("Silence status produces 沉默 badge for cast slots"),
                LDHUD::ControlStatusBadge(RootAndSil,uint8(ELDCombatControlBlock::Cast)),FString(TEXT("沉默")));
            FLDCombatActionReceipt Blocked;Blocked.Origin=ELDCombatRequestOrigin::Direct;Blocked.Entry=ELDCombatEntry::Q;
            Blocked.Phase=ELDCombatPhase::Rejected;Blocked.Reject=ELDCombatReject::ControlBlocked;
            TestEqual(TEXT("A control refusal of a skill names the own status that blocks casting"),
                LDHUD::CombatReceiptSlotNotice(Blocked,RootAndSil),FString(TEXT("沉默中，无法使用")));
            Blocked.Entry=ELDCombatEntry::Dash;
            TestEqual(TEXT("A control refusal of the dash names the own status that blocks moving"),
                LDHUD::CombatReceiptSlotNotice(Blocked,RootAndSil),FString(TEXT("定身中，无法使用")));
            FLDCombatStatusView TauntSt;TauntSt.StatusId=uint8(ELDDemoStatusId::Taunt);TauntSt.ControlBlocks=uint8(ELDCombatControlBlock::Cast);
            TestEqual(TEXT("A taunt stops the dash though its projection names cast only"),
                LDHUD::CombatReceiptSlotNotice(Blocked,{TauntSt},uint8(ELDCombatControlBlock::Displacement)),FString(TEXT("嘲讽中，无法使用")));
            TestEqual(TEXT("Silence alone never explains a refused dash"),
                LDHUD::CombatReceiptSlotNotice(Blocked,{SilSt},uint8(ELDCombatControlBlock::Displacement)),LDHUD::CombatRejectText(ELDCombatReject::ControlBlocked));
            Blocked.Entry=ELDCombatEntry::Q;
            TestEqual(TEXT("A self-moving skill refused under a root names the root (the slot's gates include displacement)"),
                LDHUD::CombatReceiptSlotNotice(Blocked,{RootSt},uint8(ELDCombatControlBlock::Cast)|uint8(ELDCombatControlBlock::Displacement)),FString(TEXT("定身中，无法使用")));
            Blocked.Entry=ELDCombatEntry::Dash;
            TestEqual(TEXT("Without a known status the refusal stays generic"),
                LDHUD::CombatReceiptSlotNotice(Blocked),LDHUD::CombatRejectText(ELDCombatReject::ControlBlocked));
            TestEqual(TEXT("Stun outranks Silence/Root with 眩晕 badge"),
                LDHUD::ControlStatusBadge({RootSt,SilSt,StunSt},uint8(ELDCombatControlBlock::Cast)),FString(TEXT("眩晕")));

            LDHUD::FActionInput DashIn;DashIn.Slot=LDHUD::EActionSlot::Dash;DashIn.bProjected=true;DashIn.bHasSource=true;
            DashIn.Name=TEXT("冲刺");DashIn.bControlled=true;
            DashIn.ControlLabel=LDHUD::ControlStatusBadge(RootAndSil,uint8(ELDCombatControlBlock::Displacement));
            LDHUD::FActionContext ActCtx;ActCtx.KeyLabel=TEXT("D");ActCtx.bOwnContext=true;ActCtx.bPlaying=true;ActCtx.bAlive=true;
            ActCtx.bClock=true;ActCtx.NowMs=1000;
            const LDHUD::FActionView DashView=LDHUD::Action(DashIn,ActCtx);
            TestTrue(TEXT("Rooted Dash slot shows Controlled look and 定身 badge"),
                LDHUD::ActionLook(DashView,false)==LDHUD::EActionLook::Controlled&&DashView.LockBadge==TEXT("定身"));

            LDHUD::FActionInput PhaseIn;PhaseIn.Slot=LDHUD::EActionSlot::Q;PhaseIn.bProjected=true;PhaseIn.bHasSource=true;PhaseIn.Name=TEXT("肘击");
            LDHUD::FActionContext LockedCtx=ActCtx;LockedCtx.bPlaying=false;
            const LDHUD::FActionView LockedView=LDHUD::Action(PhaseIn,LockedCtx);
            TestEqual(TEXT("Phase-locked (!bPlaying) slot shows 禁 badge"),LockedView.LockBadge,FString(TEXT("禁")));

            LDHUD::FActionInput ReturnIn=PhaseIn;ReturnIn.ServerReject=ELDCombatReject::NotStarted;ReturnIn.ServerBlock=LDHUD::CombatRejectText(ELDCombatReject::NotStarted);
            TestEqual(TEXT("Rest return countdown (NotStarted) slot shows 禁 badge"),LDHUD::Action(ReturnIn,ActCtx).LockBadge,FString(TEXT("禁")));

            for(const ELDCombatReject Ordinary:{ELDCombatReject::Cooldown,ELDCombatReject::MomentumShort,ELDCombatReject::Busy})
            {
                LDHUD::FActionInput OrdIn=PhaseIn;
                OrdIn.ServerReject=Ordinary;
                OrdIn.ServerBlock=LDHUD::CombatRejectText(Ordinary);
                if(Ordinary==ELDCombatReject::Cooldown){OrdIn.ReadyAtMs=3000;OrdIn.CooldownMs=4000;}
                if(Ordinary==ELDCombatReject::MomentumShort){OrdIn.MomentumCostP2=3000;ActCtx.bMomentumKnown=true;ActCtx.MomentumP2=1000;}
                TestTrue(TEXT("Cooling / momentum-short / busy slots do not show 禁 badge"),
                    LDHUD::Action(OrdIn,ActCtx).LockBadge.IsEmpty());
            }
        }
    }
    return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FLDHUDLiveSkillTooltipTest,"Lockdown.Rules.HUDLiveSkillTooltip",EAutomationTestFlags::EditorContext|EAutomationTestFlags::EngineFilter)
bool FLDHUDLiveSkillTooltipTest::RunTest(const FString& Parameters)
{
    TSharedPtr<const FLDDemoContentSnapshot> Snapshot;FString Error;
    if(!TestTrue(TEXT("Approved runtime content loads"),LDDemoEntry::LoadRuntimeContent(Snapshot,Error)&&Snapshot.IsValid())){return false;}
    const FLDDemoContentDefinitions& Content=Snapshot->Get();

    // The directional Q delivery with card_encore and build_blaze installed, and 25 CooldownHaste.
    const FName SkillId(TEXT("craft_q_directional"));
    const FLDDemoAbilityDefinition* Ab=Content.Abilities.FindByPredicate([](const FLDDemoAbilityDefinition& A){return A.Id==TEXT("craft_q_directional");});
    const FLDDemoCardDefinition* Encore=Content.Cards.FindByPredicate([](const FLDDemoCardDefinition& C){return C.Id==TEXT("card_encore");});
    if(!TestTrue(TEXT("Catalog contains craft_q_directional and card_encore"),Ab&&Encore)){return false;}

    FLDProgressionView Build;Build.bValid=true;Build.Generation=1;Build.Life=1;Build.Level=5;
    FLDActiveSlotView SlotQ;SlotQ.Slot=0;SlotQ.DefinitionId=SkillId;
    Build.Actives={SlotQ};
    FLDCardInstanceView C1;C1.Serial=1;C1.DefinitionId=TEXT("card_encore");C1.Target.Kind=ELDCardTargetKind::Skill;C1.Target.Active=SkillId;
    FLDCardInstanceView C2;C2.Serial=2;C2.DefinitionId=TEXT("build_blaze");C2.Target.Kind=ELDCardTargetKind::Skill;C2.Target.Active=SkillId;
    FLDCardInstanceView StoredCard;StoredCard.Serial=4;StoredCard.DefinitionId=TEXT("card_practice");
    Build.Cards={C1,C2,StoredCard};


    // Combat owner attributes: AD = 100, AP = 120, MaxHP = 1500, Resist = 40, CooldownHaste = 25.
    FLDCombatOwnerView OwnCombat;OwnCombat.Generation=1;OwnCombat.Life=1;OwnCombat.bHasBody=true;
    auto MakeAttr=[](ELDProjectedAttribute Attr,int64 WholeValue)
    {
        FLDCombatAttributeRowView Row;Row.Attribute=uint8(Attr);
        Row.Final.Numerator=WholeValue;Row.Final.Denominator=1;
        return Row;
    };
    OwnCombat.Attributes={
        MakeAttr(ELDProjectedAttribute::AD,100),
        MakeAttr(ELDProjectedAttribute::AP,120),
        MakeAttr(ELDProjectedAttribute::MaxHP,1500),
        MakeAttr(ELDProjectedAttribute::Resist,40),
        MakeAttr(ELDProjectedAttribute::CooldownHaste,25)
    };

    LDHUD::FActionInput In;In.Slot=LDHUD::EActionSlot::Q;In.bProjected=true;In.bHasSource=true;
    In.DefinitionId=SkillId;In.Name=LDHUD::ContentName(&Content,SkillId.ToString());
    In.MomentumCostP2=Ab->Values.MomentumCostP2;In.CooldownMs=Ab->Values.CooldownMs;
    LDHUD::FActionContext Ctx;Ctx.KeyLabel=TEXT("Q");Ctx.bOwnContext=true;Ctx.bPlaying=true;Ctx.bAlive=true;
    Ctx.bClock=true;Ctx.NowMs=5000;Ctx.bMomentumKnown=true;Ctx.MomentumP2=10000;
    Ctx.Card=LDHUD::CardStatsOf(Build.Level,OwnCombat.Attributes);
    const LDHUD::FActionView ActView=LDHUD::Action(In,Ctx);

    // The crafted tooltip reads the composed skill: its name, the server's next cooldown and cost in the summary.
    In.NextCooldownMs=4200;
    const LDHUD::FLiveSkillTooltip Tip=LDHUD::EvaluateLiveSkillTooltip(ActView,In,Ctx,&Build,&OwnCombat,&Content,false);
    TestTrue(TEXT("The crafted tooltip names the composed skill"),!Tip.Detail.Name.IsEmpty()&&!Tip.Detail.Body.IsEmpty());
    TestEqual(TEXT("The crafted tooltip takes the server's next cooldown"),Tip.FinalCooldownMs,int64(4200));
    TestTrue(TEXT("The summary shows that cooldown to 0.1 s"),Tip.Detail.Summary.Contains(TEXT("冷却 4.2 秒")));

    OwnCombat.bUnlimitedSkills=true;
    In.NextCooldownMs=0;
    In.MomentumCostP2=0;
    const auto UnlimitedTip=LDHUD::EvaluateLiveSkillTooltip(ActView,In,Ctx,&Build,&OwnCombat,&Content,false);
    TestEqual(TEXT("An unlimited skill shows its zero issued cooldown"),UnlimitedTip.FinalCooldownMs,int64(0));
    TestEqual(TEXT("An unlimited skill shows its zero cost with cards installed"),UnlimitedTip.FinalMomentumCostP2,int64(0));
    OwnCombat.bUnlimitedSkills=false;

    // #328 §4.4: 6-player tactical scoreboard combines roster, leader crown, the final turf's spray bar and sighted skills.
    FLDPublicMatchView Public;Public.Generation=1;Public.Phase=ELDMatchPhase::CaptureOpen;
    const FGuid SelfId(1,0,0,1),RivalId(2,0,0,2);
    Public.Leader.Leader=RivalId;Public.Leader.LeaderLevel=8;
    // The rival has sprayed three quarters of the turf at NowMs = 8000.
    Public.Showdown.bStarted=true;Public.Showdown.SprayMs=8000;Public.Showdown.WinScore=2;Public.CircleState=ELDCircleState::Spraying;
    {FLDSprayView& Spray=Public.Sprays.AddDefaulted_GetRef();Spray.Contender=RivalId;Spray.Presentation=1;Spray.bRunning=true;Spray.SinceMs=2000;}
    FLDLobbyView Lobby;Lobby.Members={{SelfId,TEXT("我方"),ELDContenderKind::Human,true,true},{RivalId,TEXT("敌王"),ELDContenderKind::Human,false,true}};
    FLDKillFeedView Feed;
    TMap<FGuid,LDHUD::FTacticalSighting> Sightings;
    LDHUD::FTacticalSighting SeenRival;SeenRival.Presentation=1;SeenRival.LastSeenLevel=9;SeenRival.RevealedActives[0]=Ab->NativeId;
    Sightings.Add(RivalId,SeenRival);
    const TArray<LDHUD::FTacticalScoreRow> TacRows=LDHUD::BuildTacticalScoreboard(Public,Feed,Lobby,SelfId,Sightings,&Build,&Content,true,8000);
    TestTrue(TEXT("Tactical scoreboard lists contenders with crown, sighted level, live spray bar and sighted skill"),
        TacRows.Num()==2&&TacRows[1].bLeaderCrown&&TacRows[1].LevelText==TEXT("9")
        &&FMath::IsNearlyEqual(TacRows[1].SprayFraction,.75f)&&TacRows[1].SprayText==TEXT("6.0 / 8 秒")&&!TacRows[1].ActiveNames[0].IsEmpty());
    TestTrue(TEXT("A contender not spraying shows an empty spray bar"),TacRows[0].SprayFraction==0.f&&TacRows[0].SprayText==TEXT("0.0 / 8 秒"));
    {
        // Nobody seen, no leader and no own projection: the level cells stay blank, never "Lv.?".
        FLDPublicMatchView Unseen=Public;Unseen.Leader.Leader.Invalidate();Unseen.Leader.RunnerUp.Invalidate();
        const TArray<LDHUD::FTacticalScoreRow> Blank=LDHUD::BuildTacticalScoreboard(Unseen,Feed,Lobby,SelfId,TMap<FGuid,LDHUD::FTacticalSighting>(),nullptr,&Content,true,8000);
        TestTrue(TEXT("An unknown level is a blank cell"),Blank.Num()==2&&Blank[0].LevelText.IsEmpty()&&Blank[1].LevelText.IsEmpty());
    }
    return true;
}

#if WITH_DEV_AUTOMATION_TESTS
namespace
{
// A self-contained crafted catalog: one ground blank (with a lifesteal the craft view has no number for) and one build card.
const FName HudCraftTable(TEXT("LDHUDCraftFixture"));
const TCHAR* const HudCraftIds[]={TEXT("test_craft_ground"),TEXT("test_build_fire"),TEXT("test_build_frost")};
FLDDemoEffectDefinition HudCraftEffect(ELDDemoEffectOp Op)
{
    FLDDemoEffectDefinition Effect;Effect.Opcode=uint16(Op);return Effect;
}
FLDDemoContentDefinitions HudCraftContent()
{
    FLDDemoContentDefinitions Content;
    Content.Parameters.SkillGrowthPerLevelBp=0;
    Content.Parameters.Momentum.MaxP2=10000;
    FLDDemoAbilityDefinition Blank;Blank.Id=TEXT("test_craft_ground");Blank.WindupMs=300;
    Blank.Target.Mode=ELDDemoTargetMode::GroundPoint;Blank.Target.RangeCm.Numerator=600;
    Blank.Values.CooldownMs=6000;Blank.Values.MomentumCostP2=1500;
    FLDDemoEffectDefinition Impact=HudCraftEffect(ELDDemoEffectOp::GroundImpact);Impact.RadiusCm.Numerator=200;Impact.DelayMs=500;
    FLDDemoEffectDefinition Hit=HudCraftEffect(ELDDemoEffectOp::Damage);Hit.BaseP2=4500;
    FLDDemoEffectDefinition Leech=HudCraftEffect(ELDDemoEffectOp::Lifesteal);Leech.RatioBp=1000;
    Blank.Values.Effects={Impact,Hit,Leech};
    Content.Abilities.Add(Blank);
    FLDDemoCardDefinition Fire;Fire.Id=TEXT("test_build_fire");Fire.Form=ELDCardForm::Build;
    FLDDemoEffectDefinition Extra=HudCraftEffect(ELDDemoEffectOp::Damage);Extra.BaseP2=3000;
    FLDDemoEffectDefinition Burn=HudCraftEffect(ELDDemoEffectOp::Burn);Burn.Count=2;
    FLDDemoEffectDefinition Cost=HudCraftEffect(ELDDemoEffectOp::CraftCost);Cost.BaseP2=500;Cost.AmountMs=1000;Cost.DelayMs=150;
    Fire.Effects={Extra,Burn,Cost};
    Fire.NativeId=300;
    Content.Cards.Add(Fire);
    // A second build card with a lower native id, for the name's tie rule.
    FLDDemoCardDefinition Frost;Frost.Id=TEXT("test_build_frost");Frost.Form=ELDCardForm::Build;Frost.NativeId=200;
    Frost.Effects={HudCraftEffect(ELDDemoEffectOp::Chill)};
    Content.Cards.Add(Frost);
    for(const TCHAR* Id:HudCraftIds)
    {FLDDemoDisplayDefinition Display;Display.Id=Id;Display.Namespace=HudCraftTable.ToString();Display.NameKey=FString(Id)+TEXT(".name");Display.IconId=FString(TEXT("icon_"))+Id;Content.Display.Add(Display);}
    return Content;
}
void HudRegisterCraftTable(LDTestApprovedDisplay::FScopedTable& Table)
{
    Table.Begin(HudCraftTable);
    for(const TCHAR* Id:HudCraftIds){Table.Put(FString(Id)+TEXT(".name"),FString(Id)+TEXT("_name"));}
    Table.Register();
}
}
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FLDHUDCraftDescriptionTest,"Lockdown.Rules.HUDCraftDescription",EAutomationTestFlags::EditorContext|EAutomationTestFlags::EngineFilter)
bool FLDHUDCraftDescriptionTest::RunTest(const FString&)
{
    LDTestApprovedDisplay::FScopedTable CraftNames;HudRegisterCraftTable(CraftNames);
    const FLDDemoContentDefinitions Content=HudCraftContent();
    const FLDDemoAbilityDefinition& Blank=Content.Abilities[0];
    TestTrue(TEXT("A crafted blank is found by its flag"),LDHUD::CraftedAbility(&Content,FName(TEXT("test_craft_ground")))==&Blank);
    LDHUD::FCardStats Stats;Stats.Level=3;
    const LDHUD::FCraftDescription Bare=LDHUD::CraftDescription(Content,Blank,Stats,{});
    TestTrue(TEXT("The bare blank is described"),Bare.bKnown);
    TestEqual(TEXT("Its damage is the blank's"),Bare.Numbers.DamageP2,int64(4500));
    TestEqual(TEXT("Its impact radius"),Bare.Numbers.RadiusCm,200.);
    TestEqual(TEXT("Its impact delay"),Bare.Numbers.ImpactDelayMs,int64(500));
    TestEqual(TEXT("Its cooldown"),Bare.Numbers.CooldownMs,int64(6000));
    TestEqual(TEXT("Its momentum cost"),Bare.Numbers.MomentumCostP2,int64(1500));
    TestEqual(TEXT("Its windup"),Bare.Numbers.WindupMs,int64(300));
    // An op without a craft number keeps its generic effect line.
    const FString GenericLine=LDHUD::EffectLine(Blank.Values.Effects[2]);
    TestTrue(TEXT("An unknown op degrades to its generic line"),Bare.Numbers.Other.Contains(GenericLine)&&Bare.Body().Contains(GenericLine));
    TestTrue(TEXT("No card installed adds no build line"),!Bare.Body().Contains(TEXT("构筑：")));
    TestTrue(TEXT("The cost line ends the lines"),!Bare.Lines.IsEmpty()&&Bare.Lines.Last().Contains(TEXT("冷却 6 秒"))&&Bare.Lines.Last().Contains(TEXT("前摇 0.3 秒")));
    const FName Fire(TEXT("test_build_fire"));
    const LDHUD::FCraftDescription Two=LDHUD::CraftDescription(Content,Blank,Stats,{Fire,Fire});
    TestTrue(TEXT("Two copies are described"),Two.bKnown);
    TestEqual(TEXT("The damage components add up"),Two.Numbers.DamageP2,int64(10500));
    TestEqual(TEXT("Burn stacks add"),Two.Numbers.Burn,4);
    TestTrue(TEXT("Burn names fire"),Two.Numbers.Elements.Num()==1&&Two.Numbers.Elements[0]==ELDDemoElement::Fire);
    TestEqual(TEXT("Each copy's cooldown adds"),Two.Numbers.CooldownMs,int64(8000));
    TestEqual(TEXT("Each copy's momentum adds"),Two.Numbers.MomentumCostP2,int64(2500));
    TestEqual(TEXT("Each copy's windup adds"),Two.Numbers.WindupMs,int64(600));
    TestTrue(TEXT("Copies stack into one entry with a count"),Two.Cards.Num()==1&&Two.Cards[0].EndsWith(TEXT(" ×2")));
    {
        // Phase 4 筑墙: the wall preview reads the server's own life (LDSkillCraft::BagLifeP2), its caster max-HP share in.
        FLDDemoContentDefinitions Walled=Content;
        FLDDemoEffectDefinition Wall=HudCraftEffect(ELDDemoEffectOp::Bag);Wall.DurationMs=6000;Wall.BaseP2=20000;Wall.LimitP2=2000;Wall.MaxHPRatioBp=1000;
        Walled.Abilities[0].Values.Effects.Add(Wall);
        LDHUD::FCardStats Caster=Stats;Caster.MaxHPP2=300000;
        const LDHUD::FCraftDescription WallDescription=LDHUD::CraftDescription(Walled,Walled.Abilities[0],Caster,{});
        TestEqual(TEXT("A level 3 wall of a 3000 HP caster: 200 + 2 x 20 + 300"),WallDescription.Numbers.BagHPP2,int64(54000));
        TestEqual(TEXT("The preview is the server's wall life"),WallDescription.Numbers.BagHPP2,LDSkillCraft::BagLifeP2(Wall,Caster.Level,Caster.MaxHPP2));
    }
    // A 战术专精 slot: no damage, the burn stays, the cost and the cooldown pay their shares, the ground area grows.
    FLDDemoContentDefinitions Quiet=Content;
    Quiet.Parameters.NonAttack.CostBp=6000;Quiet.Parameters.NonAttack.CooldownBp=7000;Quiet.Parameters.NonAttack.GainBp=3500;
    const LDHUD::FCraftDescription Loud=LDHUD::CraftDescription(Quiet,Quiet.Abilities[0],Stats,{Fire});
    const LDHUD::FCraftDescription Support=LDHUD::CraftDescription(Quiet,Quiet.Abilities[0],Stats,{Fire},true);
    TestTrue(TEXT("非攻击 shows no damage"),Support.bKnown&&Loud.Numbers.DamageP2>0&&Support.Numbers.DamageP2==0);
    TestEqual(TEXT("非攻击 keeps the burn"),Support.Numbers.Burn,Loud.Numbers.Burn);
    TestEqual(TEXT("非攻击 pays its share of the cost"),Support.Numbers.MomentumCostP2,int64(1200));
    TestEqual(TEXT("战术专精 cuts the cooldown"),Support.Numbers.CooldownMs,(Loud.Numbers.CooldownMs*7000+9999)/10000);
    // Review1-A: the gain grows the covered ground, so the radius grows by its root (+35% area: x1.1619).
    TestTrue(TEXT("非攻击 grows the ground area"),FMath::IsNearlyEqual(Support.Numbers.RadiusCm,Loud.Numbers.RadiusCm*(10000+LDSkillCraft::RadiusDeltaBp(3500))/10000.,0.01)
        &&LDSkillCraft::RadiusDeltaBp(3500)==1619);
    TestTrue(TEXT("The target line names 战术专精"),Support.Delivery.Contains(LDTerms::NonAttack)&&!Loud.Delivery.Contains(LDTerms::NonAttack));
    // The name: the delivery, then the main build card (most copies, ties to the lowest native id).
    const FName Frost(TEXT("test_build_frost"));
    TestEqual(TEXT("No card names the delivery"),LDHUD::CraftedName(Content,Blank,{}),FString(TEXT("投掷")));
    TestEqual(TEXT("The description carries the name"),Two.Name,FString(TEXT("投掷·test_build_fire_name")));
    TestEqual(TEXT("A tie goes to the lowest native id"),LDHUD::CraftedName(Content,Blank,{Fire,Frost}),FString(TEXT("投掷·test_build_frost_name")));
    TestEqual(TEXT("Most copies wins"),LDHUD::CraftedName(Content,Blank,{Frost,Fire,Fire}),FString(TEXT("投掷·test_build_fire_name")));
    AddExpectedMessage(TEXT("LD_HUD_CRAFT_INVALID"),EAutomationExpectedErrorFlags::Contains,1);
    const LDHUD::FCraftDescription Bad=LDHUD::CraftDescription(Content,Blank,Stats,{FName(TEXT("test_build_missing"))});
    TestTrue(TEXT("An unknown card gives one reason line, not numbers"),!Bad.bKnown&&Bad.Lines.Num()==1);
    // The preview's lines: a slot that takes the card on its own line, refusals grouped by reason, empty slots left out.
    LDHUD::FCraftPreview Preview;Preview.bBuild=true;
    LDHUD::FCraftSlotPreview& Q=Preview.Slots.AddDefaulted_GetRef();Q.Slot=0;Q.Key=TEXT("Q");Q.Fit=LDHUD::ECraftFit::Fits;Q.Changes={TEXT("伤害 45 → 75")};
    for(uint8 Slot=1;Slot<3;++Slot)
    {
        LDHUD::FCraftSlotPreview& Row=Preview.Slots.AddDefaulted_GetRef();Row.Slot=Slot;Row.Key=Slot==1?TEXT("W"):TEXT("E");
        Row.Fit=LDHUD::ECraftFit::Fixed;Row.Reason=LDHUD::CraftFitText(Row.Fit);
    }
    LDHUD::FCraftSlotPreview& Empty=Preview.Slots.AddDefaulted_GetRef();Empty.Slot=3;Empty.Key=TEXT("R");Empty.Fit=LDHUD::ECraftFit::Empty;
    const TArray<FString> Lines=Preview.Lines();
    TestEqual(TEXT("Two preview lines"),Lines.Num(),2);
    if(Lines.Num()==2)
    {
        TestEqual(TEXT("The fitting slot shows its change"),Lines[0],FString(TEXT("[Q] 伤害 +30")));
        TestEqual(TEXT("Refusals share their reason"),Lines[1],FString(TEXT("[W E] × "))+LDHUD::CraftFitText(LDHUD::ECraftFit::Fixed));
    }
    // The behaviour chain: no card says nothing; the fire card names its delivery and its burn, without a number.
    TestTrue(TEXT("A bare blank has no behaviour line"),LDHUD::CraftBehavior(Content,Blank,Stats,{}).IsEmpty());
    const FString Behavior=LDHUD::CraftBehavior(Content,Blank,Stats,{Fire});
    TestTrue(TEXT("The behaviour chains the delivery to the burn"),Behavior.Contains(TEXT(" → "))&&Behavior.Contains(LDTerms::Burn)
        &&!Behavior.Contains(TEXT("4")));
    // One copy short of a recipe names it and the missing card; the full recipe hints nothing.
    FLDDemoContentDefinitions WithRecipe=Content;
    FLDDemoRecipeDefinition& Recipe=WithRecipe.Recipes.AddDefaulted_GetRef();
    Recipe.Id=TEXT("test_recipe_inferno");Recipe.Cards={FLDDemoRecipeCard(Fire,2)};
    const LDHUD::FRecipeHint Hint=LDHUD::RecipeOneAway(WithRecipe,Blank.Target.Mode,{Fire});
    TestTrue(TEXT("One copy short names the recipe and the card"),Hint.Recipe==FName(TEXT("test_recipe_inferno"))&&Hint.Card==Fire);
    TestFalse(TEXT("A completed recipe is no hint"),LDHUD::RecipeOneAway(WithRecipe,Blank.Target.Mode,{Fire,Fire}).IsValid());
    TestFalse(TEXT("No shared card is no hint"),LDHUD::RecipeOneAway(WithRecipe,Blank.Target.Mode,{}).IsValid());
    // P4-A body recipes: a body card's hover names the body recipe its body cards complete or are one copy short of, in the
    // skill hint's words; a skill row never hints a body recipe.
    {
        FLDDemoContentDefinitions WithBody=Content;
        const FName Wire(TEXT("test_card_live_wire")),Spiky(TEXT("test_card_spiky_hide")),Stranger(TEXT("test_card_stranger"));
        FLDDemoRecipeDefinition& Thorn=WithBody.Recipes.AddDefaulted_GetRef();
        Thorn.Id=TEXT("test_recipe_thorn_ball");Thorn.bBody=true;Thorn.Cards={FLDDemoRecipeCard(Wire,1),FLDDemoRecipeCard(Spiky,1)};
        // The synthetic recipe has no display row: its name falls back to the stable id, which reports the missing text.
        AddExpectedError(TEXT("LD_HUD_DISPLAY_TEXT_MISSING test_recipe_thorn_ball"),EAutomationExpectedErrorFlags::Contains,0);
        TestEqual(TEXT("One body card short names the recipe"),LDHUD::BodyRecipeLine(WithBody,Wire,{Wire}),
            FString(TEXT("还差一张凑成 test_recipe_thorn_ball")));
        TestEqual(TEXT("A completed body recipe is named on its cards"),LDHUD::BodyRecipeLine(WithBody,Spiky,{Wire,Spiky}),
            FString(TEXT("配方：test_recipe_thorn_ball")));
        TestTrue(TEXT("A card outside the body recipe says nothing"),LDHUD::BodyRecipeLine(WithBody,Stranger,{Wire,Spiky}).IsEmpty());
        TestTrue(TEXT("Two copies short says nothing"),LDHUD::BodyRecipeLine(WithBody,Wire,{}).IsEmpty());
        TestFalse(TEXT("A skill row never hints a body recipe"),LDHUD::RecipeOneAway(WithBody,Blank.Target.Mode,{Wire}).IsValid());
    }
    // 配方 1C: every recipe a skill completes acts, so a later row of the same size that the one missing copy completes beside an
    // earlier completed row is hinted; the hint only names a row the matcher would complete (MatchRecipes).
    FLDDemoContentDefinitions Shadowed=Content;
    const FName Other(TEXT("test_build_other")),Third(TEXT("test_build_third"));
    FLDDemoRecipeDefinition& Earlier=Shadowed.Recipes.AddDefaulted_GetRef();
    Earlier.Id=TEXT("test_recipe_earlier");Earlier.Cards={FLDDemoRecipeCard(Other,2),FLDDemoRecipeCard(Fire,1)};
    FLDDemoRecipeDefinition& Later=Shadowed.Recipes.AddDefaulted_GetRef();
    Later.Id=TEXT("test_recipe_later");Later.Cards={FLDDemoRecipeCard(Third,2),FLDDemoRecipeCard(Fire,1)};
    const LDHUD::FRecipeHint Beside=LDHUD::RecipeOneAway(Shadowed,Blank.Target.Mode,{Other,Other,Fire,Third});
    TestTrue(TEXT("A recipe completing beside an earlier one is hinted"),Beside.Recipe==FName(TEXT("test_recipe_later"))&&Beside.Card==Third);
    // A row a wider row (completed by the same copy) contains gives way to it: the wider row is the hint.
    FLDDemoContentDefinitions Nested=Content;
    FLDDemoRecipeDefinition& Narrow=Nested.Recipes.AddDefaulted_GetRef();
    Narrow.Id=TEXT("test_recipe_narrow");Narrow.Cards={FLDDemoRecipeCard(Other,1),FLDDemoRecipeCard(Third,1)};
    FLDDemoRecipeDefinition& Wide=Nested.Recipes.AddDefaulted_GetRef();
    Wide.Id=TEXT("test_recipe_wide");Wide.Cards={FLDDemoRecipeCard(Other,1),FLDDemoRecipeCard(Fire,1),FLDDemoRecipeCard(Third,1)};
    TestEqual(TEXT("The wider recipe is the hint"),LDHUD::RecipeOneAway(Nested,Blank.Target.Mode,{Other,Fire}).Recipe,FName(TEXT("test_recipe_wide")));
    return true;
}

// The in-match rule reference: every tab has lines; reactions and milestones read the terms and content.
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FLDHUDRulesReferenceTest,"Lockdown.Rules.HUDRulesReference",EAutomationTestFlags::EditorContext|EAutomationTestFlags::EngineFilter)
bool FLDHUDRulesReferenceTest::RunTest(const FString&)
{
    TSharedPtr<const FLDDemoContentSnapshot> Snapshot;FString Error;
    if(!TestTrue(TEXT("Approved runtime content loads"),LDDemoEntry::LoadRuntimeContent(Snapshot,Error)&&Snapshot.IsValid())){return false;}
    for(int32 Tab=0;Tab<int32(LDHUD::ERulesTab::Count);++Tab)
    {
        TestFalse(FString::Printf(TEXT("Tab %d has a name and lines"),Tab),LDHUD::RulesTabName(LDHUD::ERulesTab(Tab)).IsEmpty()
            ||LDHUD::RulesPage(LDHUD::ERulesTab(Tab),&Snapshot->Get()).IsEmpty());
    }
    const TArray<FString> Reactions=LDHUD::RulesPage(LDHUD::ERulesTab::Reactions,&Snapshot->Get());
    const TArray<FString> Elements=LDHUD::RulesPage(LDHUD::ERulesTab::Elements,&Snapshot->Get());
    TestTrue(TEXT("Element reference describes five standalone effects and their shared damage formula"),
        Elements.Num()==6&&Elements[0].StartsWith(TEXT("烫："))&&Elements[4].StartsWith(TEXT("馊："))
        &&Elements[2].Contains(FString::Printf(TEXT("%lld 次直接命中"),Snapshot->Get().Parameters.Elements.ShockEveryNthHit))
        &&Elements.Last().StartsWith(TEXT("R =")));
    TestTrue(TEXT("Every reaction is listed by its name"),Reactions.Num()==10&&Reactions[0].StartsWith(LDTerms::ReactionFog));
    TestEqual(TEXT("Fifteen milestone tiers"),LDHUD::RulesPage(LDHUD::ERulesTab::Stats,&Snapshot->Get()).Num(),15);
    {
        // FL-03: a camp member's growth stage is read back from its public max health, exactly or not at all.
        {
            const FLDDemoContentDefinitions& StageContent=Snapshot->Get();
            const FLDDemoMonsterDefinition* StageCamp=StageContent.Monsters.FindByPredicate([](const FLDDemoMonsterDefinition& Each){return Each.Tier==ELDDemoCampTier::Elite;});
            if(TestNotNull(TEXT("An elite camp monster exists"),StageCamp)&&StageContent.Parameters.CampGrowthMaxStage>=2)
            {
                FLDDemoMonsterDefinition StageGrown;FString StageError;
                LDCampGrowth::ScaleBody(StageContent.Parameters,*StageCamp,2,StageGrown,StageError);
                LDCampGrowth::ApplySpawnTerms(StageContent.Parameters,ELDCampAffix::None,false,StageGrown,StageError);
                TestEqual(TEXT("Stage two's health reads back as stage two"),LDHUD::CampStageOf(&StageContent,*StageCamp,ELDCampAffix::None,false,StageGrown.HPP2),2);
                TestEqual(TEXT("A health no stage gives reads as unknown"),LDHUD::CampStageOf(&StageContent,*StageCamp,ELDCampAffix::None,false,StageGrown.HPP2+1),int32(INDEX_NONE));
            }
        }
        // FL-10/FL-01/FL-03: the flow page names the silent caps and drifts from the data, not hard-coded numbers.
        const FLDDemoContentParameters& RulesParams=Snapshot->Get().Parameters;
        const FString FlowText=FString::Join(LDHUD::RulesPage(LDHUD::ERulesTab::Flow,&Snapshot->Get()),TEXT("\n"));
        TestTrue(TEXT("The flow page explains the momentum drift"),RulesParams.Momentum.IdleDelayMs<=0||FlowText.Contains(TEXT("脱战")));
        TestTrue(TEXT("The flow page explains camp growth in the camp terms"),FlowText.Contains(TEXT("营地变强"))
            &&FlowText.Contains(FString::Printf(TEXT("%s从第 %lld 段野外开放"),LDTerms::CampElite,RulesParams.CampEliteOpenSegment))
            &&!FlowText.Contains(TEXT("迷你旗"))&&!FlowText.Contains(TEXT("空投")));
        // FL-08: the respawn wait grows with the level, from the content's base and per-level terms.
        TestTrue(TEXT("The flow page says the respawn wait grows with the level"),RulesParams.RespawnBaseMs<=0
            ||(FlowText.Contains(TEXT("等级越高越久"))&&RulesParams.RespawnBaseMs%1000!=0)
            ||FlowText.Contains(FString::Printf(TEXT("阵亡：基础等待 %lld 秒，每升 1 级多等 "),RulesParams.RespawnBaseMs/1000)));
        // FL-06 A8: the 野外 page states every field event's rule with its numbers from content.
        const TArray<FString> Field=LDHUD::RulesPage(LDHUD::ERulesTab::Field,&Snapshot->Get());
        const FString FieldText=FString::Join(Field,TEXT("\n"));
        const auto Line=[&Field](const TCHAR* Lead){const FString* Hit=Field.FindByPredicate([Lead](const FString& Each){return Each.StartsWith(Lead);});return Hit?*Hit:FString();};
        for(const FString& Each:Field)
        {
            int32 Split=INDEX_NONE;
            TestTrue(TEXT("Every field rule uses a short expandable topic header"),Each.FindChar(TEXT('：'),Split)&&Split>0&&Split<8);
        }
        TestEqualSensitive(TEXT("The airdrop rule"),Line(LDTerms::Airdrop),FString::Printf(TEXT("%s：落地后 30 秒内，站在落点 1.5 米内且离得最近的人拿到（处于复活保护时不算）。拿到后按野外段 +%lld / +%lld / +%lld 流量、+%lld 属性点，回复 20%% 最大生命、回满劲（+80），移速 +20%% 持续 8 秒。"),
            LDTerms::Airdrop,RulesParams.AirdropRewardXP,RulesParams.AirdropRewardXPF2,RulesParams.AirdropRewardXPF3,RulesParams.AirdropRewardPoints));
        TestTrue(TEXT("The mini flag rule says one sprays alone, two pause, leaving or control clears, and what it pays"),
            Line(LDTerms::MiniFlag).Contains(TEXT("只有你一人"))&&Line(LDTerms::MiniFlag).Contains(TEXT("暂停"))&&Line(LDTerms::MiniFlag).Contains(TEXT("清空进度"))
            &&Line(LDTerms::MiniFlag).Contains(FString::Printf(TEXT("+%d 属性点"),RulesParams.Objective.FlagPoints)));
        TestTrue(TEXT("The arena explains the survivor finish and the timeout damage tiebreak"),Line(LDTerms::Arena).Contains(TEXT("至少 2 人入场"))
            &&Line(LDTerms::Arena).Contains(TEXT("最后活下来的人提前胜出"))&&Line(LDTerms::Arena).Contains(TEXT("超时只比圈内活人对圈内对手的总伤害"))
            &&Line(LDTerms::Arena).Contains(FString::Printf(TEXT("擂主拿 %d 属性点，入场每满 %d 人再加 1 点（夹在 %d–%d 点之间"),
                RulesParams.Objective.ArenaPoints,RulesParams.Objective.ArenaEntrantsPerPoint,RulesParams.Objective.ArenaPointsMin,RulesParams.Objective.ArenaPointsMax))
            &&Line(LDTerms::Arena).Contains(FString::Printf(TEXT("各保底 +%d 属性点"),RulesParams.Objective.ArenaFloorPoints)));
        TestTrue(TEXT("The locker rule says one opens at a time and what breaks it"),Line(LDTerms::Locker).Contains(TEXT("只能一人操作"))
            &&Line(LDTerms::Locker).Contains(TEXT("挨打或吃硬控都会打断")));
        TestTrue(TEXT("The dealer rule says it flees, leaves and pays the last hit"),Line(LDTerms::Peddler).Contains(TEXT("不还手只会逃跑"))
            &&Line(LDTerms::Peddler).Contains(FString::Printf(TEXT("最后一击的人 +%d 属性点"),RulesParams.Explore.PeddlerPoints)));
        TestTrue(TEXT("The Boss rule names its leave from the data"),Line(LDTerms::Boss).Contains(TEXT("第 3 段野外结束还没倒"))
            &&Line(LDTerms::Boss).Contains(FString::Printf(TEXT("+%lld 属性点"),RulesParams.BossStatPoints))
            &&Line(LDTerms::Boss).Contains(FString::Printf(TEXT("%d 颗属性回血球（每人最多捡 %d 颗）"),RulesParams.Economy.BossOrbs,RulesParams.Economy.BossOrbPickLimit)));
        TestTrue(TEXT("The trending rule names the pool accrual, the bounty range and the assist share"),Line(LDTerms::Leader).Contains(TEXT("每存活 90 秒 头顶悬赏 +1 点"))
            &&Line(LDTerms::Leader).Contains(FString::Printf(TEXT("悬赏：+%lld 流量、攒下的悬赏点数（%lld–%lld 点）"),RulesParams.BountyXP,RulesParams.BountyPoints,RulesParams.BountyMaxPoints))
            &&Line(LDTerms::Leader).Contains(FString::Printf(TEXT("助攻者各 +%lld 属性点并回满劲"),RulesParams.BountyAssistPoints)));
        TestTrue(TEXT("The affix rule names the clear points and the audit's limit"),Line(TEXT("营地词条")).Contains(FString::Printf(TEXT("年终奖 +%d 属性点"),RulesParams.Affix.BonusPoints))
            &&Line(TEXT("营地词条")).Contains(TEXT("团建给 流量 ×1.5")));
        TestTrue(TEXT("The marker rule says an uncredited clear voids it"),Line(TEXT("挂牌营地")).Contains(TEXT("直接作废")));
        TestTrue(TEXT("The field page names the per-segment kill point cap"),RulesParams.KillPointsPerSegment<=0
            ||Line(TEXT("击杀选手")).Contains(FString::Printf(TEXT("前 %lld 次击杀"),RulesParams.KillPointsPerSegment)));
        TestTrue(TEXT("The field page explains commissions in the camp and XP terms"),Line(LDTerms::CommissionTitle).Contains(LDTerms::CampElite)
            &&!FieldText.Contains(TEXT("经验"))&&!FieldText.Contains(TEXT("精英"))&&!FieldText.Contains(TEXT("高档")));
        // FL-01: the commission line names its reward size from content: the base XP and the two-camp route's share.
        TestTrue(TEXT("The commission rule names the base reward and the two-camp share"),RulesParams.CommissionFirstSegment<1
            ||(Line(LDTerms::CommissionTitle).Contains(FString::Printf(TEXT("%lld 起"),RulesParams.CommissionBaseXP))
                &&Line(LDTerms::CommissionTitle).Contains(FString::Printf(TEXT("%lld%%"),RulesParams.CommissionMidRewardBp/100))));
        const FString FinalText=FString::Join(LDHUD::RulesPage(LDHUD::ERulesTab::Final,&Snapshot->Get()),TEXT("\n"));
        TestTrue(TEXT("The final page says sprays pay points, kills pay XP below the top level and points at it, and what else a kill gives"),
            FinalText.Contains(FString::Printf(TEXT("每人前 %lld 次喷满各 +%lld 属性点"),RulesParams.TurfSprayPointCap,RulesParams.TurfSprayPoints))
            &&RulesParams.ShowdownKillHealMaxHPBp%100==0&&RulesParams.ShowdownKillMomentumP2%100==0&&RulesParams.ShowdownKillPoints>0
            &&FinalText.Contains(FString::Printf(TEXT("已满级的击杀者改为 +%lld 属性点、已满级的助攻者 +%lld 属性点"),RulesParams.ShowdownKillPoints,RulesParams.AssistPoints))
            &&FinalText.Contains(FString::Printf(TEXT("击杀者并立即回复 %lld%% 最大生命和 %lld 劲"),
                RulesParams.ShowdownKillHealMaxHPBp/100,RulesParams.ShowdownKillMomentumP2/100)));
    }
    TestTrue(TEXT("The menu opens on the current phase's tab"),LDHUD::RulesTabFor(ELDMatchPhase::Rest,false)==LDHUD::ERulesTab::Build
        &&LDHUD::RulesTabFor(ELDMatchPhase::Development,false)==LDHUD::ERulesTab::Field
        &&LDHUD::RulesTabFor(ELDMatchPhase::CaptureOpen,true)==LDHUD::ERulesTab::Final&&LDHUD::RulesTabName(LDHUD::ERulesTab::Field)==TEXT("野外"));
    return true;
}
// FL-06: the field site plates name the points each site pays, or the one state the player cannot read off the world.
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FLDHUDFieldSitePlatesTest,"Lockdown.Rules.HUDFieldSitePlates",EAutomationTestFlags::EditorContext|EAutomationTestFlags::EngineFilter)
bool FLDHUDFieldSitePlatesTest::RunTest(const FString&)
{
    FLDDemoContentParameters P;
    P.AirdropRewardPoints=2;P.Objective.FlagPoints=1;P.Objective.ArenaPoints=2;P.Explore.LockerPoints=1;P.Explore.LockerChannelMs=3000;
    P.Objective.ArenaEntrantsPerPoint=3;
    P.Explore.PeddlerPoints=2;P.CampMarkHighPoints=1;P.CampMarkElitePoints=2;
    FLDAirdropView Drop;Drop.Phase=ELDAirdropPhase::Landed;
    TestEqualSensitive(TEXT("A drop names its points"),LDHUD::AirdropPlateName(Drop,&P,false),FString(TEXT("天降外卖 +2 属性点")));
    TestEqualSensitive(TEXT("A protected foot at a landed drop is told it does not count"),LDHUD::AirdropPlateName(Drop,&P,true),FString(TEXT("天降外卖 · 保护中不算")));
    Drop.Phase=ELDAirdropPhase::Announced;
    TestEqualSensitive(TEXT("Before it lands protection is not mentioned"),LDHUD::AirdropPlateName(Drop,&P,true),FString(TEXT("天降外卖 +2 属性点")));
    TestEqualSensitive(TEXT("Without content no number is guessed"),LDHUD::AirdropPlateName(Drop,nullptr,false),FString(LDTerms::Airdrop));
    FLDObjectiveView Goal;Goal.Kind=ELDObjectiveKind::MiniFlag;Goal.Phase=ELDObjectivePhase::Announced;
    TestEqualSensitive(TEXT("An announced flag names its points"),LDHUD::ObjectivePlateName(Goal,&P,true),FString(TEXT("喷漆小旗 +1 属性点")));
    Goal.Phase=ELDObjectivePhase::Open;Goal.bContested=true;
    TestEqualSensitive(TEXT("A contested flag says it is paused"),LDHUD::ObjectivePlateName(Goal,&P,false),FString(LDTerms::FlagContested));
    TestEqualSensitive(TEXT("The own protected foot in the open flag is told first"),LDHUD::ObjectivePlateName(Goal,&P,true),FString(TEXT("喷漆小旗 · 保护中不算")));
    Goal.Kind=ELDObjectiveKind::Arena;
    TestEqualSensitive(TEXT("Before stepping across, the arena names both the reward and the commitment"),
        LDHUD::ObjectivePlateName(Goal,&P,false),FString(TEXT("擂台 2 属性点，入场每满3人+1 · 只进不出")));
    {
        FLDDemoContentParameters Held=P;Held.Objective.ArenaPointsMin=5;Held.Objective.ArenaPointsMax=7;Held.Objective.ArenaFloorPoints=2;
        TestEqualSensitive(TEXT("Phase 2D: the arena plate names the held winner range and the damage floor"),
            LDHUD::ObjectivePlateName(Goal,&Held,false),FString(TEXT("擂台 5–7 属性点，打过伤害保底 2 · 只进不出")));
    }
    TestEqualSensitive(TEXT("Protection does not exempt an arena entrant from the rail"),
        LDHUD::ObjectivePlateName(Goal,&P,true),LDHUD::ObjectivePlateName(Goal,&P,false));
    // B-1: everyone sees the real channel bar; only the opener reads 你在开.
    FLDLockerView Locker;Locker.PositionCm=FVector(100.,0.,0.);
    LDHUD::FSitePlate Site=LDHUD::LockerPlate(Locker,&P,50000,false,false);
    TestTrue(TEXT("An idle locker names its points and has no bar"),Site.Name==TEXT("快递柜 +1 属性点")&&Site.Progress<0.f);
    Locker.bChanneling=true;Locker.ChannelSinceT=48500;
    Site=LDHUD::LockerPlate(Locker,&P,50000,false,false);
    TestTrue(TEXT("Someone else's channel shows its real progress, not who"),Site.Name==TEXT("快递柜 +1 属性点")&&FMath::IsNearlyEqual(Site.Progress,.5f));
    Site=LDHUD::LockerPlate(Locker,&P,50000,true,false);
    TestTrue(TEXT("The own channel reads 你在开 with the same bar"),Site.Name==LDTerms::LockerOwnOpening&&FMath::IsNearlyEqual(Site.Progress,.5f));
    TestTrue(TEXT("A protected foot at someone else's locker is told it does not count"),LDHUD::LockerPlate(Locker,&P,50000,false,true).Name==TEXT("快递柜 · 保护中不算"));
    TestTrue(TEXT("Without content the bar has no length"),LDHUD::LockerPlate(Locker,nullptr,50000,false,false).Progress<0.f);
    FLDLockerView Far=Locker;Far.PositionCm=FVector(5000.,0.,0.);
    FLDLockerView Idle=Locker;Idle.bChanneling=false;Idle.PositionCm=FVector(0.,0.,0.);
    const TArray<FLDLockerView> Out={Far,Idle,Locker};
    TestEqual(TEXT("The own channel is the channelling locker nearest the own foot"),LDHUD::OwnOpeningLocker(Out,true,FVector::ZeroVector),2);
    TestEqual(TEXT("Without the owner flag no locker is the own"),LDHUD::OwnOpeningLocker(Out,false,FVector::ZeroVector),int32(INDEX_NONE));
    FLDFieldMarkerView Marker;Marker.Kind=ELDFieldMarkerKind::Elite;Marker.Phase=ELDFieldMarkerPhase::Revealed;
    TestEqualSensitive(TEXT("A revealed marker plate names its tier and points"),LDHUD::MarkerPlateName(Marker,&P),FString(TEXT("大野挂牌 +2 属性点")));
    Marker.Phase=ELDFieldMarkerPhase::Expired;
    TestTrue(TEXT("A marker no longer open has no plate"),LDHUD::MarkerPlateName(Marker,&P).IsEmpty());
    TestEqualSensitive(TEXT("The dealer's plate names its points"),LDHUD::PeddlerName(&P),FString(TEXT("二手贩子 +2 属性点")));
    FLDOwnerState Own;Own.LifePhase=ELDLifePhase::Alive;Own.ProtectedUntilMs=1000;
    TestTrue(TEXT("Protection counts only while it runs and the clock is known"),LDHUD::OwnProtected(Own,true,999)&&!LDHUD::OwnProtected(Own,true,1000)
        &&!LDHUD::OwnProtected(Own,false,999));
    return true;
}
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FLDHUDCastLookTest,"Lockdown.Rules.HUDCastLook",EAutomationTestFlags::EditorContext|EAutomationTestFlags::EngineFilter)
bool FLDHUDCastLookTest::RunTest(const FString& Parameters)
{
    // Three build cards: fire twice over frost once (fire is main), and a heavy one with water and a knockback.
    FLDDemoCardDefinition Fire;Fire.Id=TEXT("test_look_fire");Fire.Form=ELDCardForm::Build;Fire.NativeId=300;
    Fire.Effects={HudCraftEffect(ELDDemoEffectOp::Damage),HudCraftEffect(ELDDemoEffectOp::Burn)};
    FLDDemoCardDefinition Frost;Frost.Id=TEXT("test_look_frost");Frost.Form=ELDCardForm::Build;Frost.NativeId=200;
    Frost.Effects={HudCraftEffect(ELDDemoEffectOp::Chill)};
    FLDDemoCardDefinition Shove;Shove.Id=TEXT("test_look_shove");Shove.Form=ELDCardForm::Build;Shove.NativeId=100;
    Shove.Effects={HudCraftEffect(ELDDemoEffectOp::Knockback),HudCraftEffect(ELDDemoEffectOp::Wet)};
    const TArray<const FLDDemoCardDefinition*> FireMain={&Frost,&Fire,&Fire};
    TestTrue(TEXT("The main card has the most copies"),LDCastLook::MainCard(FireMain)==&Fire);
    TestTrue(TEXT("A tie goes to the lowest native id"),LDCastLook::MainCard({&Fire,&Frost})==&Frost);
    TestNull(TEXT("No build card, no main card"),LDCastLook::MainCard({}));
    const uint8 Packed=LDCastLook::ElementsOf(FireMain);
    TestTrue(TEXT("The main card's element leads, the others accent"),LDCastLook::MainElement(Packed)==ELDDemoElement::Fire
        &&LDCastLook::Carries(Packed,ELDDemoElement::Chill)&&!LDCastLook::Carries(Packed,ELDDemoElement::Water)
        &&LDCastLook::Accents(Packed).Num()==1&&LDCastLook::Accents(Packed)[0]==ELDDemoElement::Chill&&LDObservation::IsElementsByte(Packed));
    TestEqual(TEXT("A single element is the main one with no accent"),LDCastLook::ElementsOf({&Shove}),uint8(ELDDemoElement::Water));
    TestEqual(TEXT("No card, no elements"),LDCastLook::ElementsOf({}),uint8(0));
    // The composed look: a flight's reach and radius, a self area's radius scaled by the reshapes, a landing's radius.
    FLDDemoTargetDefinition Flight;Flight.Mode=ELDDemoTargetMode::DirectionProjectile;Flight.RangeCm.Numerator=900;Flight.ProjectileRadiusCm.Numerator=45;
    FLDDemoAbilityValues Values;Values.Effects={HudCraftEffect(ELDDemoEffectOp::Damage),HudCraftEffect(ELDDemoEffectOp::Burn),HudCraftEffect(ELDDemoEffectOp::Chill)};
    const LDCastLook::FThreatTerms NoThreat;
    const FLDObservedCastView Bolt=LDCastLook::Compose(Flight,Values,10000,FireMain,NoThreat);
    TestTrue(TEXT("A damaging flight is a strike at its range and radius"),Bolt.Delivery==uint8(ELDDemoTargetMode::DirectionProjectile)+1
        &&Bolt.ReachCm==900&&Bolt.WidthCm==45&&LDCastLook::TierOf(Bolt)==LDCastLook::ETier::Strike&&Bolt.Ops==0&&Bolt.Elements==Packed);
    FLDDemoTargetDefinition Self;Self.Mode=ELDDemoTargetMode::Self;
    FLDDemoEffectDefinition Area=HudCraftEffect(ELDDemoEffectOp::SelfArea);Area.RadiusCm.Numerator=300;
    FLDDemoEffectDefinition Push=HudCraftEffect(ELDDemoEffectOp::Knockback);Push.DistanceCm.Numerator=200;
    FLDDemoAbilityValues Heavy;Heavy.Effects={Area,Push,HudCraftEffect(ELDDemoEffectOp::Shield)};
    const FLDObservedCastView Burst=LDCastLook::Compose(Self,Heavy,15000,{&Shove},NoThreat);
    TestTrue(TEXT("A self area that knocks back is heavy at its scaled radius"),Burst.ReachCm==450&&LDCastLook::TierOf(Burst)==LDCastLook::ETier::Heavy
        &&LDCastLook::Has(Burst,LDCastLook::Knockback)&&LDCastLook::Has(Burst,LDCastLook::Shield)&&!LDCastLook::Has(Burst,LDCastLook::Stun)
        &&LDCastLook::Marks(Burst,LDCastLook::Displace)&&!LDCastLook::Marks(Burst,LDCastLook::Control));
    FLDDemoTargetDefinition Ground;Ground.Mode=ELDDemoTargetMode::GroundPoint;Ground.RangeCm.Numerator=600;
    FLDDemoEffectDefinition Impact=HudCraftEffect(ELDDemoEffectOp::GroundImpact);Impact.RadiusCm.Numerator=200;
    FLDDemoAbilityValues Landing;Landing.Effects={Impact,HudCraftEffect(ELDDemoEffectOp::Zone),HudCraftEffect(ELDDemoEffectOp::Bag)};
    const FLDObservedCastView Drop=LDCastLook::Compose(Ground,Landing,10000,{},NoThreat);
    TestTrue(TEXT("A landing without damage warns at its radius and shows its creations"),Drop.WidthCm==200&&Drop.ReachCm==600
        &&LDCastLook::TierOf(Drop)==LDCastLook::ETier::Strike&&LDCastLook::Has(Drop,LDCastLook::Zone)&&LDCastLook::Has(Drop,LDCastLook::Obstacle)
        &&Drop.Elements==0);
    // The layered presentation: the delivery's look and motion, the main element's ink and burst, the accent.
    const LDHitVfx::FSkillLook BoltLook=LDHitVfx::CastLookOf(Bolt);
    FLDObservedCastView Plain=Bolt;Plain.Elements=0;
    TestTrue(TEXT("An element tints the cast and an accent rides along"),BoltLook.bElement&&BoltLook.Tint==LDHitVfx::ElementTint(uint8(ELDDemoElement::Fire))
        &&BoltLook.Release==LDHitVfx::EBurst::Flame&&BoltLook.Accent==LDHitVfx::ElementTint(uint8(ELDDemoElement::Chill))
        &&!LDHitVfx::CastLookOf(Plain).bElement&&LDHitVfx::CastLookOf(Plain).Release==LDHitVfx::EBurst::Muzzle&&LDHitVfx::CastLookOf(Plain).Accent.A==0.f);
    TestTrue(TEXT("A self cast keeps its aura burst with an element"),LDHitVfx::CastLookOf(Burst).Release==LDHitVfx::EBurst::Aura
        &&LDHitVfx::CastLookOf(Burst).bElement);
    TestTrue(TEXT("A push lands the ram's hit; a targeted strike its own"),LDSliceVfx::SkillSystemsOf(Burst).Hit==LDSliceVfx::ESystem::RamHit
        &&[]{FLDObservedCastView Strike;Strike.Delivery=uint8(ELDDemoTargetMode::Unit)+1;Strike.Tier=uint8(LDCastLook::ETier::Strike);
            return LDSliceVfx::SkillSystemsOf(Strike).Hit==LDSliceVfx::ESystem::ElbowHit&&LDSliceVfx::SkillSystemsOf(Strike).Release==LDSliceVfx::ESystem::ElbowRelease;}()
        &&LDSliceVfx::SkillSystemsOf(FLDObservedCastView()).Release==LDSliceVfx::ESystem::Count);
    TestTrue(TEXT("Motion follows the delivery"),LDActionMotion::FamilyOf(false,0,Bolt.Delivery)==LDActionMotion::EFamily::OneHandThrow
        &&LDActionMotion::FamilyOf(false,0,Drop.Delivery)==LDActionMotion::EFamily::HeavySlam&&LDActionMotion::FamilyOf(false,0,Burst.Delivery)==LDActionMotion::EFamily::Ready);
    const LDAudioFeel::FCastVoice BoltVoice=LDAudioFeel::VoiceOf(Bolt),BurstVoice=LDAudioFeel::VoiceOf(Burst),DropVoice=LDAudioFeel::VoiceOf(Drop);
    TestTrue(TEXT("Audio layers delivery, element and weight"),BoltVoice.Delivery!=ELDSkillVoice::None&&BoltVoice.Element!=ELDSkillVoice::None&&BoltVoice.Hit==BoltVoice.Delivery
        &&BurstVoice.Hit!=ELDSkillVoice::None&&BurstVoice.Hit!=BoltVoice.Hit&&DropVoice.Hit==DropVoice.Delivery&&DropVoice.Element==ELDSkillVoice::None
        &&LDAudioFeel::VoiceOf(FLDObservedCastView()).Delivery==ELDSkillVoice::None);
    TestTrue(TEXT("A module adds its cue under the release; none without one"),BurstVoice.Module==ELDAudioCue::SelfShieldHit
        &&BoltVoice.Module==ELDAudioCue::None&&DropVoice.Module==ELDAudioCue::None
        &&[&]{FLDObservedCastView Dash=Burst;Dash.Ops|=LDCastLook::Dash;return LDAudioFeel::VoiceOf(Dash).Module==ELDAudioCue::SelfDash;}());
    // The observed elements byte refuses a main element that is also an accent and an accent without a main.
    TestFalse(TEXT("A main element is never its own accent"),LDObservation::IsElementsByte(uint8(1|(1<<3))));
    TestFalse(TEXT("No accent without a main element"),LDObservation::IsElementsByte(uint8(1<<4)));
    // Every effect operation with a world look adds exactly its module; the numbers-only ones add none.
    const struct {ELDDemoEffectOp Op;uint16 Module;} Modules[]={
        {ELDDemoEffectOp::Swap,LDCastLook::Swap},{ELDDemoEffectOp::ReflectStance,LDCastLook::Reflect},
        {ELDDemoEffectOp::ChainBounce,LDCastLook::Bounce},{ELDDemoEffectOp::WallBounce,LDCastLook::Bounce},{ELDDemoEffectOp::ProjectileReturn,LDCastLook::Return},
        {ELDDemoEffectOp::ProjectilePierce,LDCastLook::Pierce},{ELDDemoEffectOp::Flight,LDCastLook::Pierce},{ELDDemoEffectOp::Dash,LDCastLook::Dash},
        {ELDDemoEffectOp::DashBack,LDCastLook::Dash},{ELDDemoEffectOp::SelfBuff,LDCastLook::Buff},{ELDDemoEffectOp::Cleanse,LDCastLook::Buff},
        {ELDDemoEffectOp::Heal,LDCastLook::Heal},{ELDDemoEffectOp::Shield,LDCastLook::Shield},{ELDDemoEffectOp::Bag,LDCastLook::Obstacle},
        {ELDDemoEffectOp::ContactTrap,LDCastLook::Trap},{ELDDemoEffectOp::CraftCost,0},{ELDDemoEffectOp::StatScale,0},{ELDDemoEffectOp::Bleed,0}};
    for(const auto& Row:Modules)
    {
        TestEqual(FString::Printf(TEXT("Module of op %d"),int32(Row.Op)),LDCastLook::ModuleOf(Row.Op),Row.Module);
    }
    return true;
}
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FLDCastThreatTierTest,"Lockdown.Rules.CastThreatTier",EAutomationTestFlags::EditorContext|EAutomationTestFlags::EngineFilter)
bool FLDCastThreatTierTest::RunTest(const FString&)
{
    // The caster's level sets the damage share's denominator; the thresholds come from the content parameters.
    FLDDemoContentParameters Parameters;
    Parameters.MaxHP.BaseP2=86000;Parameters.MaxHP.PerLevelP2=12500;
    Parameters.ThreatHeavyDamageBp=2500;Parameters.ThreatAreaDamageBp=1500;
    Parameters.ThreatWideAreaRadiusCm.Numerator=357;Parameters.ThreatDisplaceCm.Numerator=150;
    const LDCastLook::FThreatTerms Terms=LDCastLook::ThreatTermsOf(Parameters,3,0,0,0);
    TestEqual(TEXT("The reference is the caster level's base max HP"),Terms.ReferenceHPP2,int64(111000));
    TestTrue(TEXT("The thresholds are the parameters"),Terms.HeavyDamageBp==2500&&Terms.AreaDamageBp==1500
        &&FMath::IsNearlyEqual(Terms.WideAreaRadiusCm,357.)&&FMath::IsNearlyEqual(Terms.DisplaceCm,150.));
    const auto Hit=[](int64 BaseP2){FLDDemoEffectDefinition E=HudCraftEffect(ELDDemoEffectOp::Damage);E.BaseP2=BaseP2;return E;};
    const auto TierOf=[&Terms](const FLDDemoTargetDefinition& Target,TArray<FLDDemoEffectDefinition> Effects,const LDCastLook::FThreatTerms* With=nullptr)
    {
        FLDDemoAbilityValues Values;Values.Effects=MoveTemp(Effects);
        return LDCastLook::Compose(Target,Values,10000,{},With?*With:Terms);
    };
    FLDDemoTargetDefinition Flight;Flight.Mode=ELDDemoTargetMode::DirectionProjectile;Flight.RangeCm.Numerator=900;Flight.ProjectileRadiusCm.Numerator=45;
    FLDDemoTargetDefinition Self;Self.Mode=ELDDemoTargetMode::Self;
    // Damage alone: a devastating flight is heavy, an ordinary one a strike.
    const FLDObservedCastView Big=TierOf(Flight,{Hit(30000)});
    TestTrue(TEXT("A damage-only flight past the heavy share is heavy, with no marks"),LDCastLook::TierOf(Big)==LDCastLook::ETier::Heavy&&Big.Threat==0);
    TestTrue(TEXT("An ordinary damage-only flight is a strike"),LDCastLook::TierOf(TierOf(Flight,{Hit(5000)}))==LDCastLook::ETier::Strike);
    const auto Charge=TierOf(Flight,{HudCraftEffect(ELDDemoEffectOp::Charge),HudCraftEffect(ELDDemoEffectOp::ProjectilePierce)});
    const auto PublicWindup=LDCastLook::PublicAt(Charge,1000,1300);
    TestTrue(TEXT("Only a composed charge has the visible charge mark; it does not change the threat tier"),
        LDCastLook::Marks(Charge,LDCastLook::ChargeWindup)&&!LDCastLook::Marks(Big,LDCastLook::ChargeWindup)
        &&LDCastLook::TierOf(Charge)==LDCastLook::ETier::None);
    TestTrue(TEXT("The observer sees the charged windup while its release modules remain private"),
        LDCastLook::Marks(PublicWindup,LDCastLook::ChargeWindup)&&PublicWindup.Ops==0&&LDCastLook::Has(Charge,LDCastLook::Pierce));
    // A wide area lowers the bar.
    const auto Area=[](int32 Cm){FLDDemoEffectDefinition E=HudCraftEffect(ELDDemoEffectOp::SelfArea);E.RadiusCm.Numerator=Cm;return E;};
    TestTrue(TEXT("A wide self area at the area share is heavy"),LDCastLook::TierOf(TierOf(Self,{Area(400),Hit(20000)}))==LDCastLook::ETier::Heavy);
    TestTrue(TEXT("The same share over a small area is a strike"),LDCastLook::TierOf(TierOf(Self,{Area(300),Hit(20000)}))==LDCastLook::ETier::Strike);
    // A dash only moves the caster.
    const FLDObservedCastView Dash=TierOf(Self,{HudCraftEffect(ELDDemoEffectOp::Dash)});
    TestTrue(TEXT("A dash without damage is harmless and shows its module"),LDCastLook::TierOf(Dash)==LDCastLook::ETier::None
        &&Dash.Threat==0&&LDCastLook::Has(Dash,LDCastLook::Dash));
    TestTrue(TEXT("A dash with ordinary contact damage is a strike"),LDCastLook::TierOf(TierOf(Self,{HudCraftEffect(ELDDemoEffectOp::Dash),Hit(5000)}))==LDCastLook::ETier::Strike);
    // Displacement and control.
    const auto Push=[](ELDDemoEffectOp Op,int32 Cm){FLDDemoEffectDefinition E=HudCraftEffect(Op);E.DistanceCm.Numerator=Cm;return E;};
    const FLDObservedCastView Nudge=TierOf(Flight,{Hit(3000),Push(ELDDemoEffectOp::Knockback,100)});
    TestTrue(TEXT("A short push is a strike without the displacement mark"),LDCastLook::TierOf(Nudge)==LDCastLook::ETier::Strike&&Nudge.Threat==0);
    const FLDObservedCastView Shove=TierOf(Flight,{Hit(3000),Push(ELDDemoEffectOp::Pull,200)});
    TestTrue(TEXT("A long pull is heavy and marks displacement"),LDCastLook::TierOf(Shove)==LDCastLook::ETier::Heavy
        &&LDCastLook::Marks(Shove,LDCastLook::Displace)&&!LDCastLook::Marks(Shove,LDCastLook::Control));
    const FLDObservedCastView Trade=TierOf(Flight,{Hit(1000),HudCraftEffect(ELDDemoEffectOp::Swap)});
    TestTrue(TEXT("A swap always displaces"),LDCastLook::TierOf(Trade)==LDCastLook::ETier::Heavy&&LDCastLook::Marks(Trade,LDCastLook::Displace));
    const FLDObservedCastView Stun=TierOf(Flight,{HudCraftEffect(ELDDemoEffectOp::Stun)});
    TestTrue(TEXT("A stun is heavy and marks control"),LDCastLook::TierOf(Stun)==LDCastLook::ETier::Heavy&&LDCastLook::Marks(Stun,LDCastLook::Control));
    // The parameters govern: a higher heavy share turns the same flight into a strike.
    LDCastLook::FThreatTerms Strict=Terms;Strict.HeavyDamageBp=4000;
    TestTrue(TEXT("Raising the heavy share demotes the flight"),LDCastLook::TierOf(TierOf(Flight,{Hit(30000)},&Strict))==LDCastLook::ETier::Strike);
    // The damage counts zone pulses and the share-of-health damage to its cap.
    FLDDemoEffectDefinition Zone=HudCraftEffect(ELDDemoEffectOp::Zone);Zone.Count=4;
    FLDDemoEffectDefinition Pulse=HudCraftEffect(ELDDemoEffectOp::ZoneDamage);Pulse.BaseP2=1000;
    FLDDemoEffectDefinition Share=HudCraftEffect(ELDDemoEffectOp::HpDamage);Share.MaxHPRatioBp=1000;Share.LimitP2=5000;
    FLDDemoAbilityValues Sum;Sum.Effects={Hit(2000),Zone,Pulse,Share};
    TestEqual(TEXT("Damage adds packages, zone pulses and the capped health share"),LDCastLook::ThreatDamageP2(Sum,Terms),int64(2000+4*1000+5000));
    return true;
}
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FLDHUDDeliveryPlaceholderTest,"Lockdown.Rules.HUDDeliveryPlaceholder",EAutomationTestFlags::EditorContext|EAutomationTestFlags::EngineFilter)
bool FLDHUDDeliveryPlaceholderTest::RunTest(const FString&)
{
    // Each delivery stands in with an existing, imported skill picture while its own is pending; the stand-ins differ.
    const ELDDemoTargetMode Modes[]={ELDDemoTargetMode::GroundPoint,ELDDemoTargetMode::DirectionProjectile,ELDDemoTargetMode::Unit,ELDDemoTargetMode::Self};
    TSet<FString> Seen;
    for(const ELDDemoTargetMode Mode:Modes)
    {
        const FString Icon=LDHUD::DeliveryPlaceholderIcon(Mode);
        TestTrue(FString::Printf(TEXT("Delivery %d has a stand-in that is not pending art"),int32(Mode)),!Icon.IsEmpty()&&!LDUIIcons::IsPendingArt(Icon)
            &&!LDUIIcons::PackageFor(Icon).IsEmpty());
        Seen.Add(Icon);
    }
    TestEqual(TEXT("Every delivery has its own stand-in"),Seen.Num(),4);
    return true;
}
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FLDCastLayersTest,"Lockdown.Rules.CastLayers",EAutomationTestFlags::EditorContext|EAutomationTestFlags::EngineFilter)
bool FLDCastLayersTest::RunTest(const FString&)
{
    // Every delivery x element state x tier x mark composes valid layers within the budget, its warning at the composed
    // geometry, from the public look alone.
    const ELDDemoTargetMode Modes[]={ELDDemoTargetMode::GroundPoint,ELDDemoTargetMode::DirectionProjectile,ELDDemoTargetMode::Unit,ELDDemoTargetMode::Self};
    const uint8 ElementStates[]={0,1,2,3,4,5,uint8(1|(1<<4))};
    bool bValid=true,bBudget=true,bGeometry=true,bOthers=true,bSelfRelease=true;
    for(const ELDDemoTargetMode Mode:Modes)
    for(const uint8 Elements:ElementStates)
    for(uint8 Tier=0;Tier<=2;++Tier)
    for(uint8 Threat=0;Threat<=3;++Threat)
    {
        FLDObservedCastView Cast;Cast.Delivery=uint8(Mode)+1;Cast.Elements=Elements;Cast.Tier=Tier;Cast.Threat=Tier==2?Threat:0;
        Cast.ReachCm=Mode==ELDDemoTargetMode::Self?320:900;Cast.WidthCm=Mode==ELDDemoTargetMode::DirectionProjectile?45:Mode==ELDDemoTargetMode::GroundPoint?220:0;
        for(const bool bOwn:{true,false})
        {
            const auto Tell=LDSliceVfx::CastLayers(Cast,LDSliceVfx::ECastPhase::Telegraph,bOwn);
            const auto Release=LDSliceVfx::CastLayers(Cast,LDSliceVfx::ECastPhase::Release,bOwn);
            bBudget&=!Tell.IsEmpty()&&Tell.Num()<=LDSliceVfx::MaxTelegraphLayers
                &&Release.Num()<=(bOwn?LDSliceVfx::MaxReleaseLayersOwn:LDSliceVfx::MaxReleaseLayersOther);
            for(const auto& Layer:Tell){bValid&=Layer.System!=LDSliceVfx::ESystem::Count&&Layer.Width>0.f;}
            for(const auto& Layer:Release)
            {
                bValid&=Layer.bZapSpark||Layer.BodyEvent!=LDSliceVfx::EBodyEvent::Count
                    ||(Layer.System!=LDSliceVfx::ESystem::Count&&Layer.Width>0.f&&Layer.Seconds>0.f);
            }
            const auto IsSelfRelease=[](const LDSliceVfx::FCastLayer& Layer)
            {
                return Layer.BodyEvent==LDSliceVfx::EBodyEvent::SelfRelease&&Layer.Anchor==LDSliceVfx::ECastAnchor::Floor
                    &&!Layer.bAlong&&Layer.System==LDSliceVfx::ESystem::Count;
            };
            bSelfRelease&=Mode==ELDDemoTargetMode::Self
                ? Release.Num()==1&&IsSelfRelease(Release[0]) : !Release.ContainsByPredicate(IsSelfRelease);
            const LDSliceVfx::FCastLayer& Shape=Tell[0];
            if(Mode==ELDDemoTargetMode::DirectionProjectile){bGeometry&=Shape.System==LDSliceVfx::ESystem::HoseTell&&Shape.bAlong&&Shape.Width==45.f&&!Shape.bSized;}
            if(Mode==ELDDemoTargetMode::Self){bGeometry&=Shape.System==LDSliceVfx::ESystem::SeetheTell&&Shape.Width==320.f&&!Shape.bSized;}
            // Others' warnings are the same layers as the caster's own: danger information never degrades.
            if(!bOwn)
            {
                const auto Own=LDSliceVfx::CastLayers(Cast,LDSliceVfx::ECastPhase::Telegraph,true);
                bOthers&=Own.Num()==Tell.Num();
                for(int32 I=0;I<Own.Num()&&I<Tell.Num();++I){bOthers&=Own[I].System==Tell[I].System&&Own[I].Width==Tell[I].Width&&Own[I].Ink==Tell[I].Ink;}
            }
        }
    }
    TestTrue(TEXT("Every layer names a generated system or an authored release"),bValid);
    TestTrue(TEXT("Only self casts trigger the authored self release at the caster's feet"),bSelfRelease);
    TestTrue(TEXT("Every cast stays within its layer budget"),bBudget);
    TestTrue(TEXT("The warning takes the composed geometry, unscaled"),bGeometry);
    TestTrue(TEXT("Others' warnings equal the caster's own"),bOthers);
    // The heavy tier's ring carries its mark's ink; a displacing self area adds the danger ring at its radius.
    FLDObservedCastView Heavy;Heavy.Delivery=uint8(ELDDemoTargetMode::Self)+1;Heavy.Tier=uint8(LDCastLook::ETier::Heavy);Heavy.ReachCm=320;
    FLDObservedCastView PlainSelf=Heavy;PlainSelf.ReachCm=0;PlainSelf.Tier=0;
    const auto PlainRelease=LDSliceVfx::CastLayers(PlainSelf,LDSliceVfx::ECastPhase::Release,true);
    TestTrue(TEXT("A self cast with zero area uses the same authored release"),PlainRelease.Num()==1
        &&PlainRelease[0].BodyEvent==LDSliceVfx::EBodyEvent::SelfRelease);
    Heavy.Threat=LDCastLook::Displace;
    const auto Marked=LDSliceVfx::CastLayers(Heavy,LDSliceVfx::ECastPhase::Telegraph,false);
    TestTrue(TEXT("A displacing self area rings its radius with the danger ring"),Marked.ContainsByPredicate([](const LDSliceVfx::FCastLayer& L)
        {return L.System==LDSliceVfx::ESystem::RingDanger&&L.Width==320.f&&L.Ink==LDSliceVfx::ECastInk::Displace;})
        &&Marked.ContainsByPredicate([](const LDSliceVfx::FCastLayer& L){return L.System==LDSliceVfx::ESystem::CastBrace&&L.Width==150.f;})
        &&Marked[0].Glow==LDSliceVfx::HeavyEdgeGlow);
    Heavy.Threat=LDCastLook::Control;
    TestTrue(TEXT("A controlling cast's ring is in the control ink"),LDSliceVfx::CastLayers(Heavy,LDSliceVfx::ECastPhase::Telegraph,false)
        .ContainsByPredicate([](const LDSliceVfx::FCastLayer& L){return L.Width==150.f&&L.Ink==LDSliceVfx::ECastInk::Control;}));
    FLDObservedCastView Light=Heavy;Light.Tier=uint8(LDCastLook::ETier::Strike);Light.Threat=0;
    TestFalse(TEXT("A strike has no heavy ring"),LDSliceVfx::CastLayers(Light,LDSliceVfx::ECastPhase::Telegraph,true)
        .ContainsByPredicate([](const LDSliceVfx::FCastLayer& L){return L.Width==150.f;}));
    TestTrue(TEXT("No cast, no layers"),LDSliceVfx::CastLayers(FLDObservedCastView(),LDSliceVfx::ECastPhase::Telegraph,true).IsEmpty());
    // Hits by module: a push the ram's, a pull the grab's, a heavy damage-only flight no module hit of its own.
    FLDObservedCastView Flight;Flight.Delivery=uint8(ELDDemoTargetMode::DirectionProjectile)+1;Flight.Tier=uint8(LDCastLook::ETier::Heavy);
    TestEqual(TEXT("A damage-only heavy flight has no module hit"),LDSliceVfx::SkillSystemsOf(Flight).Hit,LDSliceVfx::ESystem::Count);
    Flight.Ops=LDCastLook::Pull;
    TestEqual(TEXT("A pull lands the grab's hit"),LDSliceVfx::SkillSystemsOf(Flight).Hit,LDSliceVfx::ESystem::GrabHit);
    Flight.Ops|=LDCastLook::Knockback;
    TestEqual(TEXT("A push lands the ram's hit"),LDSliceVfx::SkillSystemsOf(Flight).Hit,LDSliceVfx::ESystem::RamHit);
    return true;
}
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FLDCastLayerBudgetTest,"Lockdown.Rules.CastLayerBudget",EAutomationTestFlags::EditorContext|EAutomationTestFlags::EngineFilter)
bool FLDCastLayerBudgetTest::RunTest(const FString&)
{
    using namespace LDImpactFx;
    // Eight bodies each warning (one kept danger layer and one decor layer) and releasing twice: the pool sheds others'
    // oldest decoration first, then the own, and never a kept danger layer.
    TArray<FBudgetEntry> Live;
    for(int32 Body=0;Body<8;++Body)
    {
        const bool bOwn=Body==0;
        Live.Add({EBudget::Telegraph,bOwn,true});
        Live.Add({EBudget::Telegraph,bOwn,false});
        Live.Add({EBudget::Release,bOwn,false});
        Live.Add({EBudget::Release,bOwn,false});
        for(int32 Hit=0;Hit<4;++Hit){Live.Add({EBudget::Hit,bOwn,false});}
    }
    bool bKeptStays=true,bOthersFirst=true;
    for(const EBudget Budget:{EBudget::Telegraph,EBudget::Release,EBudget::Hit})
    {
        TArray<FBudgetEntry> Pool=Live;
        for(;;)
        {
            const int32 Pick=PickEviction(Pool,Budget,BudgetCap[int32(Budget)]);
            if(Pick==INDEX_NONE){break;}
            bKeptStays&=!Pool[Pick].bKept;
            if(Pool[Pick].bOwn){bOthersFirst&=!Pool.ContainsByPredicate([Budget](const FBudgetEntry& E){return E.Budget==Budget&&!E.bOwn&&!E.bKept;});}
            Pool.RemoveAt(Pick);
        }
        int32 Count=0;for(const FBudgetEntry& E:Pool){Count+=E.Budget==Budget?1:0;}
        TestTrue(FString::Printf(TEXT("Budget %d fits its cap or keeps only danger layers"),int32(Budget)),Count<=BudgetCap[int32(Budget)]
            ||!Pool.ContainsByPredicate([Budget](const FBudgetEntry& E){return E.Budget==Budget&&!E.bKept;}));
    }
    TestTrue(TEXT("A kept danger layer is never evicted"),bKeptStays);
    TestTrue(TEXT("Others' decoration goes before the own"),bOthersFirst);
    TArray<FBudgetEntry> Danger;for(int32 I=0;I<20;++I){Danger.Add({EBudget::Telegraph,false,true});}
    TestEqual(TEXT("Only danger layers left: nothing goes"),PickEviction(Danger,EBudget::Telegraph,BudgetCap[int32(EBudget::Telegraph)]),int32(INDEX_NONE));
    TestTrue(TEXT("The caps fit the pool"),BudgetCap[0]+BudgetCap[1]+BudgetCap[2]<=MaxBursts);
    // 24 flights and 12 areas (six of one look): the nearest keep their decoration within the caps.
    TArray<FDecorCandidate> Candidates;
    for(int32 I=0;I<24;++I){Candidates.Add({uint8(ELDObservedProjectileLook::Chalk),true,double(I)});}
    for(int32 I=0;I<12;++I){Candidates.Add({I<6?uint8(ELDObservedProjectileLook::AreaFire):uint8(uint8(ELDObservedProjectileLook::AreaWater)+I%3),false,double(I)});}
    const TArray<bool> Shown=DecorShown(Candidates);
    int32 Flights=0,Areas=0,Fire=0;
    for(int32 I=0;I<Candidates.Num();++I)
    {
        if(!Shown[I]){continue;}
        if(Candidates[I].bFlight){++Flights;bOthersFirst&=I<MaxFlightDecor;}else{++Areas;Fire+=Candidates[I].Look==uint8(ELDObservedProjectileLook::AreaFire)?1:0;}
    }
    TestTrue(TEXT("The nearest flights keep their wake within the cap"),Flights==MaxFlightDecor&&Shown[0]&&!Shown[MaxFlightDecor]);
    TestTrue(TEXT("Areas keep their interior within the cap and per look"),Areas==MaxAreaDecor&&Fire==MaxAreaDecorPerLook);
    return true;
}
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FLDCastLookPreReleaseTest,"Lockdown.Rules.CastLookPreRelease",EAutomationTestFlags::EditorContext|EAutomationTestFlags::EngineFilter)
bool FLDCastLookPreReleaseTest::RunTest(const FString&)
{
    FLDObservedCastView Cast;
    Cast.Delivery=uint8(ELDDemoTargetMode::DirectionProjectile)+1;Cast.Elements=1;Cast.Ops=LDCastLook::Pull|LDCastLook::Bounce;
    Cast.Threat=LDCastLook::Displace;Cast.Tier=uint8(LDCastLook::ETier::Heavy);Cast.ReachCm=900;Cast.WidthCm=45;
    const FLDObservedCastView Windup=LDCastLook::PublicAt(Cast,1000,1300);
    TestTrue(TEXT("Before its release others read no modules"),Windup.Ops==0);
    TestTrue(TEXT("Before its release the delivery, elements, marks, tier and geometry are public"),Windup.Delivery==Cast.Delivery
        &&Windup.Elements==Cast.Elements&&Windup.Threat==Cast.Threat&&Windup.Tier==Cast.Tier&&Windup.ReachCm==900&&Windup.WidthCm==45);
    TestTrue(TEXT("From its release the modules are public"),LDCastLook::PublicAt(Cast,1300,1300)==Cast&&LDCastLook::PublicAt(Cast,1500,1300)==Cast);
    TestTrue(TEXT("An immediate cast shows its modules"),LDCastLook::PublicAt(Cast,1000,0)==Cast);
    return true;
}
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FLDHUDDeliveryPickerTest,"Lockdown.Rules.HUDDeliveryPicker",EAutomationTestFlags::EditorContext|EAutomationTestFlags::EngineFilter)
bool FLDHUDDeliveryPickerTest::RunTest(const FString&)
{
    // Q's four crafted rows, a hit card that every delivery carries and a demolition card a locked release cannot carry.
    FLDDemoContentDefinitions Content;
    Content.Parameters.Momentum.MaxP2=10000;
    Content.Parameters.Milestone.InstallmentMsPerMomentum=150;
    const struct {const TCHAR* Id;ELDDemoAbilityId Native;ELDDemoTargetMode Mode;int64 CostP2;} Rows[]={
        {TEXT("craft_q_ground"),ELDDemoAbilityId::CraftQGround,ELDDemoTargetMode::GroundPoint,1500},
        {TEXT("craft_q_directional"),ELDDemoAbilityId::CraftQDirectional,ELDDemoTargetMode::DirectionProjectile,9200},
        {TEXT("craft_q_targeted"),ELDDemoAbilityId::CraftQTargeted,ELDDemoTargetMode::Unit,1500},
        {TEXT("craft_q_self"),ELDDemoAbilityId::CraftQSelf,ELDDemoTargetMode::Self,1500}};
    for(const auto& Row:Rows)
    {
        FLDDemoAbilityDefinition Ability;Ability.Id=Row.Id;Ability.NativeId=uint8(Row.Native);
        Ability.Target.Mode=Row.Mode;Ability.Values.MomentumCostP2=Row.CostP2;Content.Abilities.Add(Ability);
    }
    FLDDemoCardDefinition Fire;Fire.Id=TEXT("test_build_fire");Fire.Form=ELDCardForm::Build;
    {
        FLDDemoEffectDefinition Hit=HudCraftEffect(ELDDemoEffectOp::Damage);Hit.BaseP2=1000;
        FLDDemoEffectDefinition Cost=HudCraftEffect(ELDDemoEffectOp::CraftCost);Cost.BaseP2=500;
        Fire.Effects={Hit,Cost};
    }
    FLDDemoCardDefinition Wrecker;Wrecker.Id=TEXT("test_build_wreck");Wrecker.Form=ELDCardForm::Build;
    {
        FLDDemoEffectDefinition Wreck=HudCraftEffect(ELDDemoEffectOp::Demolish);Wreck.RadiusCm.Numerator=200;
        Wrecker.Effects={Wreck};
    }
    Content.Cards={Fire,Wrecker};
    FLDProgressionView View;View.bValid=true;View.Level=1;
    FLDActiveSlotView Q;Q.DefinitionId=TEXT("craft_q_ground");Q.Slot=0;
    View.Actives={Q};
    const auto Install=[&View](uint16 Serial,const TCHAR* Card)
    {
        FLDCardInstanceView& Row=View.Cards.AddDefaulted_GetRef();Row.Serial=Serial;Row.DefinitionId=Card;
        Row.Target.Kind=ELDCardTargetKind::Skill;Row.Target.Active=TEXT("craft_q_ground");
    };
    Install(1,TEXT("test_build_fire"));Install(2,TEXT("test_build_wreck"));Install(3,TEXT("test_build_fire"));
    LDHUD::FSlotKeys Keys;Keys.Keys[0]=TEXT("Q");Keys.Keys[1]=TEXT("W");Keys.Keys[2]=TEXT("E");
    const LDHUD::FDeliveryPicker Picker=LDHUD::DeliveryPicker(View,&Content,0,Keys);
    TestTrue(TEXT("A crafted slot shows the four deliveries"),Picker.bShown&&!Picker.bLocked&&Picker.Options.Num()==4);
    if(Picker.Options.Num()==4)
    {
        TestTrue(TEXT("In the order ground, directional, targeted, self"),Picker.Options[0].Mode==ELDDemoTargetMode::GroundPoint
            &&Picker.Options[1].Mode==ELDDemoTargetMode::DirectionProjectile&&Picker.Options[2].Mode==ELDDemoTargetMode::Unit
            &&Picker.Options[3].Mode==ELDDemoTargetMode::Self);
        TestTrue(TEXT("The held delivery is marked and keeps every card"),Picker.Options[0].bCurrent&&Picker.Options[0].Keep.Num()==3
            &&Picker.Options[0].Line(&Content)==TEXT("当前"));
        TestTrue(TEXT("Self carries the demolition too"),Picker.Options[3].Keep.Num()==3&&Picker.Options[3].Back.IsEmpty());
        TestTrue(TEXT("Targeted cannot carry the demolition"),Picker.Options[2].Keep.Num()==2&&Picker.Options[2].Back.Num()==1
            &&Picker.Options[2].Back[0]==FName(TEXT("test_build_wreck")));
        // 9200 + 500 + 500 passes the 10000 bar: product decision 2026-12, every card stays (as ApplySetDelivery keeps it) and
        // the 2 momentum past the bar show as 2 x 0.15 s = 0.3 s of extra cooldown.
        const LDHUD::FDeliveryOption& Directional=Picker.Options[1];
        TestTrue(TEXT("Past the momentum bar every card is kept"),Directional.Keep.Num()==3&&Directional.Back.IsEmpty());
        TestEqual(TEXT("and the cost past the bar shows as extra cooldown"),Directional.OverBarMs,int64(300));
        TestTrue(TEXT("on the option's line: ")+Directional.Line(&Content),Directional.Line(&Content).Contains(TEXT("冷却 +0.3")));
        TestEqual(TEXT("Under the bar no extra cooldown shows"),Picker.Options[3].OverBarMs,int64(0));
    }
    // Before R2 the empty E is locked: it shows the rest that opens it.
    const LDHUD::FDeliveryPicker Locked=LDHUD::DeliveryPicker(View,&Content,2,Keys);
    TestTrue(TEXT("A locked slot shows the rest that opens it"),Locked.bShown&&Locked.bLocked&&Locked.UnlockRest==2&&Locked.Options.IsEmpty());
    TestEqual(TEXT("Delivery names"),LDHUD::DeliveryName(ELDDemoTargetMode::GroundPoint),FString(TEXT("投掷")));
    return true;
}
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FLDHUDCraftPayloadLinesTest,"Lockdown.Rules.HUDCraftPayloadLines",EAutomationTestFlags::EditorContext|EAutomationTestFlags::EngineFilter)
bool FLDHUDCraftPayloadLinesTest::RunTest(const FString&)
{
    LDTestApprovedDisplay::FScopedTable CraftNames;HudRegisterCraftTable(CraftNames);
    // The ground blank with one card carrying a zone, a shield, a pull toward the centre and a momentum gain.
    FLDDemoContentDefinitions Content=HudCraftContent();
    FLDDemoEffectDefinition Area=HudCraftEffect(ELDDemoEffectOp::Zone);Area.RadiusCm.Numerator=200;Area.DurationMs=2000;Area.IntervalMs=500;Area.Count=4;
    FLDDemoEffectDefinition Tick=HudCraftEffect(ELDDemoEffectOp::ZoneDamage);Tick.BaseP2=800;
    FLDDemoEffectDefinition Guard=HudCraftEffect(ELDDemoEffectOp::Shield);Guard.BaseP2=7000;Guard.DurationMs=3000;
    FLDDemoEffectDefinition Shove=HudCraftEffect(ELDDemoEffectOp::Knockback);Shove.DistanceCm.Numerator=100;Shove.DurationMs=200;
    FLDDemoEffectDefinition Pull=HudCraftEffect(ELDDemoEffectOp::Pull);Pull.DistanceCm.Numerator=180;Pull.DurationMs=250;Pull.bCenterOnly=true;
    FLDDemoEffectDefinition Gain=HudCraftEffect(ELDDemoEffectOp::MomentumGain);Gain.BaseP2=600;
    Content.Cards[0].Effects={Area,Tick,Guard,Shove,Pull,Gain};
    LDHUD::FCardStats Stats;
    const LDHUD::FCraftDescription Craft=LDHUD::CraftDescription(Content,Content.Abilities[0],Stats,{FName(TEXT("test_build_fire"))});
    TestTrue(TEXT("The card composes"),Craft.bKnown);
    const LDHUD::FCraftNumbers& N=Craft.Numbers;
    TestTrue(TEXT("The zone's terms"),N.ZoneRadiusCm==200.&&N.ZoneMs==2000&&N.ZonePulses==4&&N.ZoneDamageP2==800);
    TestTrue(TEXT("The shield and its time"),N.ShieldP2==7000&&N.ShieldMs==3000);
    TestTrue(TEXT("The pull toward the centre"),N.PullCm==180.&&N.bPullCenter);
    TestEqual(TEXT("The momentum gain"),N.MomentumGainP2,int64(600));
    // Only the blank's lifesteal has no number of its own.
    TestTrue(TEXT("New payloads get their own lines"),N.Other.Num()==1&&N.Other[0]==LDHUD::EffectLine(Content.Abilities[0].Values.Effects[2]));
    const FString Body=Craft.Body();
    TestTrue(TEXT("The pull replaces the knockback"),Body.Contains(TEXT("拉向中心 1.8 米"))&&!Body.Contains(LDTerms::WorkshopKnockback));
    TestTrue(TEXT("The zone line"),Body.Contains(TEXT("区域 2 米 · 2 秒 · 4 跳 · 每跳 8")));
    TestTrue(TEXT("The shield line"),Body.Contains(FString::Printf(TEXT("%s 70 · 3 秒"),LDTerms::Shield)));
    return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FLDHUDStatusFoldTest,"Lockdown.Rules.HUDStatusFold",EAutomationTestFlags::EditorContext|EAutomationTestFlags::EngineFilter)
bool FLDHUDStatusFoldTest::RunTest(const FString&)
{
    using FChip=LDHUD::FObservedCard::FStatusChip;
    const auto Make=[](const TCHAR* Tip,bool bPositive){FChip Chip;Chip.Tip=Tip;Chip.Glyph=Tip;Chip.bPositive=bPositive;return Chip;};
    const TArray<FChip> Chips={Make(TEXT("A+"),true),Make(TEXT("B-"),false),Make(TEXT("C+"),true),Make(TEXT("D-"),false),Make(TEXT("E+"),true)};
    const TArray<FChip> All=LDHUD::FoldStatusChips(Chips,8);
    TestTrue(TEXT("Within the budget nothing folds; harmful first, each group in order"),All.Num()==5&&All[0].Tip==TEXT("B-")&&All[1].Tip==TEXT("D-")
        &&All[2].Tip==TEXT("A+")&&All[4].Tip==TEXT("E+")&&!All[4].bFolded);
    const TArray<FChip> Folded=LDHUD::FoldStatusChips(Chips,3);
    TestEqual(TEXT("The row keeps its budget"),Folded.Num(),3);
    TestTrue(TEXT("Harmful statuses stay in sight"),Folded[0].Tip==TEXT("B-")&&Folded[1].Tip==TEXT("D-"));
    TestTrue(TEXT("The rest fold into one +N square"),Folded[2].bFolded&&Folded[2].Glyph==TEXT("+3")&&Folded[2].bPositive);
    TestEqual(TEXT("The folded square names every folded status"),Folded[2].Tip,FString(TEXT("A+\nC+\nE+")));
    TArray<FChip> WithControls=Chips;
    for(const TCHAR* Tip:{TEXT("X!"),TEXT("Y!"),TEXT("Z!")}){FChip& Control=WithControls.Add_GetRef(Make(Tip,false));Control.bControl=true;}
    const TArray<FChip> Kept=LDHUD::FoldStatusChips(WithControls,3);
    TestTrue(TEXT("Late hard controls lead and never fold, even past the budget"),Kept.Num()==4&&Kept[0].Tip==TEXT("X!")&&Kept[1].Tip==TEXT("Y!")
        &&Kept[2].Tip==TEXT("Z!")&&Kept[3].bFolded&&Kept[3].Glyph==TEXT("+5"));
    return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FLDHUDExplainPlacementTest,"Lockdown.Rules.HUDExplainPlacement",EAutomationTestFlags::EditorContext|EAutomationTestFlags::EngineFilter)
bool FLDHUDExplainPlacementTest::RunTest(const FString&)
{
    const FVector2D Screen(1920.,1080.),Size(400.,200.),Dock(1500.,280.);
    const FBox2D Source(FVector2D(900.,800.),FVector2D(1000.,860.));
    const LDHUD::FExplainPlace Clear=LDHUD::PlaceExplanation(Source,Size,Screen,{},8.f,16.f,Dock);
    TestTrue(TEXT("Clear space: right above its source"),!Clear.bDocked&&!Clear.bCovers&&Clear.TopLeft.Equals(FVector2D(750.,592.)));
    const TArray<FBox2D> Above={FBox2D(FVector2D(0.,500.),FVector2D(1920.,795.))};
    const LDHUD::FExplainPlace Below=LDHUD::PlaceExplanation(Source,Size,Screen,Above,8.f,16.f,Dock);
    TestTrue(TEXT("Blocked above: below, kept on screen"),!Below.bDocked&&!Below.bCovers&&Below.TopLeft.Y>=860.&&Below.TopLeft.Y+Size.Y<=Screen.Y-16.);
    const TArray<FBox2D> Ring={FBox2D(FVector2D(0.,500.),FVector2D(1920.,1080.))};
    const LDHUD::FExplainPlace Docked=LDHUD::PlaceExplanation(Source,Size,Screen,Ring,8.f,16.f,Dock);
    TestTrue(TEXT("No room near the source: the fixed dock"),Docked.bDocked&&!Docked.bCovers&&Docked.TopLeft.Equals(Dock));
    const TArray<FBox2D> Full={FBox2D(FVector2D(0.,0.),Screen)};
    const LDHUD::FExplainPlace Least=LDHUD::PlaceExplanation(Source,Size,Screen,Full,8.f,16.f,Dock);
    TestTrue(TEXT("Nothing clear: reported as covering, still on screen"),Least.bCovers&&Least.TopLeft.X>=16.&&Least.TopLeft.Y>=16.);
    return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FLDHUDAvoidingCentreTest,"Lockdown.Rules.HUDAvoidingCentre",EAutomationTestFlags::EditorContext|EAutomationTestFlags::EngineFilter)
bool FLDHUDAvoidingCentreTest::RunTest(const FString&)
{
    const FVector2D Screen(1920.,1080.),Half(170.,170.);
    TestTrue(TEXT("A clear wish stays"),LDHUD::AvoidingCentre(FVector2D(960.,540.),Half,Screen,{},0.f,24.f).Equals(FVector2D(960.,540.)));
    TestTrue(TEXT("Off-screen wishes are pulled in"),LDHUD::AvoidingCentre(FVector2D(10.,10.),Half,Screen,{},0.f,24.f).Equals(FVector2D(170.,170.)));
    const TArray<FBox2D> Band={FBox2D(FVector2D(0.,880.),FVector2D(1920.,1080.))};
    const FVector2D Moved=LDHUD::AvoidingCentre(FVector2D(960.,900.),Half,Screen,Band,0.f,24.f);
    TestTrue(TEXT("The ring steps off the HUD band"),Moved.Y+170.<=880.+.01&&Moved.Y>=600.);
    TestTrue(TEXT("To the nearest clear spot"),FMath::Abs(Moved.X-960.)<=48.);
    const TArray<FBox2D> Full={FBox2D(FVector2D(0.,0.),Screen)};
    TestTrue(TEXT("No clear spot: the wish, kept on screen"),LDHUD::AvoidingCentre(FVector2D(960.,540.),Half,Screen,Full,0.f,96.f).Equals(FVector2D(960.,540.)));
    return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FLDHUDEdgeMarkAvoidsChromeTest,"Lockdown.Rules.HUDEdgeMarkAvoidsChrome",EAutomationTestFlags::EditorContext|EAutomationTestFlags::EngineFilter)
bool FLDHUDEdgeMarkAvoidsChromeTest::RunTest(const FString&)
{
    const FVector2D Screen(1920.,1080.),Chip(180.,32.);
    const FVector2D Below(0.,400.);
    // Nothing reserved: the tip Inset above the bottom edge, the chip Gap inward of it (the old placement).
    const LDHUD::FEdgeMarkPlace Free=LDHUD::EdgeMarkPlace(Below,Screen,Chip,{},46.f,30.f);
    TestTrue(TEXT("Tip on the bottom edge"),Free.Tip.Equals(FVector2D(960.,1034.)));
    TestTrue(TEXT("Chip inward of the tip"),Free.ChipCentre.Equals(FVector2D(960.,1034.-30.-16.)));
    // A bottom band (the action bar's stack) over the chip's spot: the chip leaves it, stays on screen, the arrow follows.
    const FBox2D Band(FVector2D(560.,860.),FVector2D(1360.,1080.));
    const TArray<FBox2D> Chrome={Band};
    const LDHUD::FEdgeMarkPlace Moved=LDHUD::EdgeMarkPlace(Below,Screen,Chip,Chrome,46.f,30.f);
    const FBox2D ChipBox(Moved.ChipCentre-Chip*.5,Moved.ChipCentre+Chip*.5);
    TestFalse(TEXT("The chip clears the band"),ChipBox.Intersect(Band));
    TestTrue(TEXT("The chip stays on screen"),ChipBox.Min.X>=0.&&ChipBox.Min.Y>=0.&&ChipBox.Max.X<=Screen.X&&ChipBox.Max.Y<=Screen.Y);
    TestTrue(TEXT("The arrow still points down"),Moved.Dir.Equals(FVector2D(0.,1.)));
    TestTrue(TEXT("The arrow keeps beside the chip"),(Moved.Tip-Moved.ChipCentre).Equals(Free.Tip-Free.ChipCentre));
    TestTrue(TEXT("The arrow's head clears the band too"),Moved.Tip.Y+14.<=Band.Min.Y+.01);
    // A diagonal goal under a wide chip: every drawn vertex of the arrow, not only the chip, clears the band.
    const LDHUD::FEdgeMarkPlace Slant=LDHUD::EdgeMarkPlace(FVector2D(400.,1000.),Screen,Chip,Chrome,46.f,30.f);
    const FVector2D Across(-Slant.Dir.Y,Slant.Dir.X);
    bool bClear=!FBox2D(Slant.ChipCentre-Chip*.5,Slant.ChipCentre+Chip*.5).Intersect(Band);
    for(const FVector2D& Vertex:{Slant.Tip+Slant.Dir*14.,Slant.Tip-Slant.Dir*10.+Across*14.,Slant.Tip-Slant.Dir*10.-Across*14.})
    {bClear&=!Band.IsInsideOrOn(Vertex)||FMath::IsNearlyEqual(Vertex.Y,Band.Min.Y,.01);}
    TestTrue(TEXT("A diagonal arrow clears the band with its chip"),bClear);
    return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FLDHUDNoticeLanePriorityTest,"Lockdown.Rules.HUDNoticeLanePriority",EAutomationTestFlags::EditorContext|EAutomationTestFlags::EngineFilter)
bool FLDHUDNoticeLanePriorityTest::RunTest(const FString&)
{
    // ULDHUD::ENoticeTone order.
    constexpr uint8 Info=0,Gain=1,Milestone=2,Reject=3,Guide=4,Card=5,Stage=6;
    TestEqual(TEXT("A stage hint cannot evict a rejection or a milestone"),
        LDHUD::LaneEvictIndex(TArray<uint8>{Milestone,Guide,Reject,Reject},Stage),INDEX_NONE);
    TestFalse(TEXT("An expired goal never enters the calm replay queue"),LDHUD::NoticeWaitsForCalm(Stage));
    TestEqual(TEXT("Four gains: an incoming refusal pushes the oldest gain out"),LDHUD::LaneEvictIndex(TArray<uint8>{Gain,Gain,Gain,Gain},Reject),0);
    TestEqual(TEXT("Four gains: a fifth gain pushes the oldest out"),LDHUD::LaneEvictIndex(TArray<uint8>{Gain,Gain,Gain,Gain},Gain),0);
    TestEqual(TEXT("Hints and refusals: an incoming gain is not told"),LDHUD::LaneEvictIndex(TArray<uint8>{Guide,Reject,Reject,Guide},Gain),int32(INDEX_NONE));
    TestEqual(TEXT("Hints and refusals: a refusal pushes the oldest refusal out"),LDHUD::LaneEvictIndex(TArray<uint8>{Guide,Reject,Reject,Guide},Reject),1);
    TestEqual(TEXT("Mixed: the oldest of the lowest rank leaves"),LDHUD::LaneEvictIndex(TArray<uint8>{Guide,Milestone,Gain,Gain},Reject),2);
    TestEqual(TEXT("Mixed: plain lines and card triggers rank lowest"),LDHUD::LaneEvictIndex(TArray<uint8>{Reject,Gain,Card,Info},Milestone),2);
    TestEqual(TEXT("A plain line never pushes a gain out"),LDHUD::LaneEvictIndex(TArray<uint8>{Gain,Milestone,Reject,Guide},Info),int32(INDEX_NONE));
    TestTrue(TEXT("没有提交 lines are refusals"),LDHUD::NoticeIsRefusal(TEXT("没有提交：积分不够。")));
    TestTrue(TEXT("The growth entry's refusal too"),LDHUD::NoticeIsRefusal(TEXT("成长入口不可用，本次没有提交。")));
    TestFalse(TEXT("Receipts are not"),LDHUD::NoticeIsRefusal(TEXT("已装上：弹簧鞋。")));
    TestTrue(TEXT("Server refusals and receipts that did not apply are"),LDHUD::NoticeIsRefusal(TEXT("没有受理：积分不够。"))
        &&LDHUD::NoticeIsRefusal(TEXT("没有生效：已经装满。")));
    // Combat HUD review (PO 2026-12-12): in combat only what concerns the fight shows; gains and hints wait for the calm.
    TestTrue(TEXT("Gains and first-match hints wait for the calm"),LDHUD::NoticeWaitsForCalm(Gain)&&LDHUD::NoticeWaitsForCalm(Guide));
    TestTrue(TEXT("Refusals, milestones, plain feedback and card triggers show at once"),!LDHUD::NoticeWaitsForCalm(Reject)
        &&!LDHUD::NoticeWaitsForCalm(Milestone)&&!LDHUD::NoticeWaitsForCalm(Info)&&!LDHUD::NoticeWaitsForCalm(Card));
    TestEqualSensitive(TEXT("The waiting gains merge into one line, a repeat counted"),
        LDHUD::MergeCalmNotices(TArray<FString>{TEXT("A"),TEXT("B"),TEXT("A"),FString()}),FString(TEXT("A "))+LDTerms::CopiesBadge(2)+TEXT("；B"));
    TestTrue(TEXT("Nothing waiting merges into nothing"),LDHUD::MergeCalmNotices(TArray<FString>()).IsEmpty());
    FLDCombatOwnerView Fight;
    TestFalse(TEXT("No combat event yet is calm"),LDHUD::LaneInCombat(&Fight,3000,5000,10000));
    TestFalse(TEXT("No own projection is calm"),LDHUD::LaneInCombat(nullptr,3000,5000,10000));
    // The last event at 9000 (BuildSafeAtMs 12000 with a 3 s window): in combat for MOMENTUM.IdleDelayMs (5 s) after it.
    Fight.BuildSafeAtMs=12000;
    TestTrue(TEXT("Within the idle delay of the last event is combat"),LDHUD::LaneInCombat(&Fight,3000,5000,13999));
    TestFalse(TEXT("The idle delay after the last event is calm"),LDHUD::LaneInCombat(&Fight,3000,5000,14000));
    return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FLDHUDBarStatusRowTest,"Lockdown.Rules.HUDBarStatusRow",EAutomationTestFlags::EditorContext|EAutomationTestFlags::EngineFilter)
bool FLDHUDBarStatusRowTest::RunTest(const FString&)
{
    // The action bar's status row (combat HUD review C, PO 2026-12-12): harmful left (control first), helpful, passives last.
    TArray<LDHUD::FSelfIconView> Items;
    {LDHUD::FSelfIconView Icon;Icon.bPositive=true;Items.Add(Icon);}
    {LDHUD::FSelfIconView Icon;Icon.Source=LDHUD::ESelfIconSource::Passive;Items.Add(Icon);}
    {LDHUD::FSelfIconView Icon;Icon.bPositive=false;Items.Add(Icon);}
    {LDHUD::FSelfIconView Icon;Icon.Kind=LDHUD::ESelfIconKind::Control;Icon.bPositive=false;Items.Add(Icon);}
    const TArray<TArray<int32>> One=LDHUD::StatusRowLayout(Items,9);
    TestTrue(TEXT("One row in order: control, harm, help, passive"),One.Num()==1&&One[0]==TArray<int32>({3,2,0,1}));
    const TArray<TArray<int32>> Wrapped=LDHUD::StatusRowLayout(Items,3);
    TestTrue(TEXT("Past a row's width the rest wraps to a second row"),Wrapped.Num()==2&&Wrapped[0]==TArray<int32>({3,2,0})&&Wrapped[1]==TArray<int32>({1}));
    TestTrue(TEXT("No icons, no rows"),LDHUD::StatusRowLayout(TArray<LDHUD::FSelfIconView>(),9).IsEmpty());
    TestEqualSensitive(TEXT("Seconds round up"),LDHUD::StatusSeconds(5001,2000),FString(TEXT("4")));
    TestTrue(TEXT("Untimed or passed shows no seconds"),LDHUD::StatusSeconds(0,2000).IsEmpty()&&LDHUD::StatusSeconds(2000,2000).IsEmpty());
    // Permanent stacks: a growth card's published count, untimed and positive, with its numbers for the popup. The bare
    // fixture card has no display text, so its name falls back to the id (logged).
    AddExpectedMessage(TEXT("LD_HUD_DISPLAY_TEXT_MISSING card_practice"),ELogVerbosity::Error,EAutomationExpectedMessageFlags::Contains,0,false);
    FLDDemoContentDefinitions Content;
    {
        FLDDemoCardDefinition& Card=Content.Cards.AddDefaulted_GetRef();Card.Id=TEXT("card_practice");
        FLDDemoEffectDefinition& Step=Card.Effects.AddDefaulted_GetRef();Step.RatioBp=500;
    }
    FLDCombatOwnerView Combat;
    TestTrue(TEXT("A zero count shows no passive"),LDHUD::PassiveStackIcons(&Combat,&Content).IsEmpty());
    {FLDCombatCardStackView Row;Row.Serial=3;Row.CardId=TEXT("card_practice");Row.Count=4;Combat.CardStacks.Add(Row);}
    const TArray<LDHUD::FSelfIconView> Passives=LDHUD::PassiveStackIcons(&Combat,&Content);
    TestTrue(TEXT("A counted card is one untimed positive passive with its stacks"),Passives.Num()==1&&Passives[0].Source==LDHUD::ESelfIconSource::Passive
        &&Passives[0].Stacks==4&&Passives[0].ExpiresAtMs==0&&Passives[0].bPositive);
    TestTrue(TEXT("Its line carries the numbers"),Passives[0].Line==TEXT("本局命中选手 4 次 · 伤害 +20%"));
    const LDHUD::FActionDetailView Popup=LDHUD::SelfIconDetail(Passives[0],&Content);
    TestTrue(TEXT("The popup leads with the numbers and names the card (no timer words: the icon has no ring)"),Popup.Body.StartsWith(Passives[0].Line)
        &&Popup.Body.Contains(TEXT("来自 构筑卡"))&&!Popup.Body.Contains(TEXT("不限时")));
    // 越杀越大: the kill growth over the per-kill share.
    Content.Parameters.Daily.GrowPerKillBp=1000;Content.Parameters.Daily.GrowMaxStacks=5;Combat.GrowPct=20;
    const TArray<LDHUD::FSelfIconView> Grown=LDHUD::PassiveStackIcons(&Combat,&Content);
    TestTrue(TEXT("The kill growth is a passive of two stacks"),Grown.Num()==2&&Grown[1].Stacks==2&&Grown[1].Line.StartsWith(TEXT("2 / 5 层")));
    TestTrue(TEXT("No own projection, no passives"),LDHUD::PassiveStackIcons(nullptr,&Content).IsEmpty());
    return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FLDHUDScoreboardHoldTest,"Lockdown.Rules.HUDTabBoardHold",EAutomationTestFlags::EditorContext|EAutomationTestFlags::EngineFilter)
bool FLDHUDScoreboardHoldTest::RunTest(const FString&)
{
    using LDHUD::EScoreboardHold;
    TestTrue(TEXT("Key up: nothing"),LDHUD::ScoreboardHold(false,false,false)==EScoreboardHold::None&&LDHUD::ScoreboardHold(false,false,true)==EScoreboardHold::None);
    TestTrue(TEXT("Held: the board replaces the build page"),LDHUD::ScoreboardHold(true,false,false)==EScoreboardHold::Board);
    TestTrue(TEXT("Held over an open C ring: wait for C's release"),LDHUD::ScoreboardHold(true,false,true)==EScoreboardHold::ReleaseRing);
    TestTrue(TEXT("Captured input (chat, menus): nothing"),LDHUD::ScoreboardHold(true,true,false)==EScoreboardHold::None);
    return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FLDHUDHotspotResultPlaceTest,"Lockdown.Rules.HUDHotspotResultPlace",EAutomationTestFlags::EditorContext|EAutomationTestFlags::EngineFilter)
bool FLDHUDHotspotResultPlaceTest::RunTest(const FString&)
{
    using LDHUD::EDailyResultPlace;
    const ELDDailyModifier Ice=ELDDailyModifier::Ice;
    const double Moment=LDHUD::DailyResultCentreSec;
    TestTrue(TEXT("Just closed: centred"),LDHUD::DailyResultPlace(true,false,Ice,0.,false)==EDailyResultPlace::Centre);
    TestTrue(TEXT("After its moment: folded into the score bug's badge"),LDHUD::DailyResultPlace(true,false,Ice,Moment,false)==EDailyResultPlace::Badge);
    TestTrue(TEXT("An open build folds it at once, clear of the wings"),LDHUD::DailyResultPlace(true,false,Ice,0.,true)==EDailyResultPlace::Badge);
    TestTrue(TEXT("Never before the vote closes, outside a rest or without a result"),
        LDHUD::DailyResultPlace(true,true,Ice,0.,false)==EDailyResultPlace::None&&LDHUD::DailyResultPlace(false,false,Ice,0.,false)==EDailyResultPlace::None
        &&LDHUD::DailyResultPlace(true,false,ELDDailyModifier::None,0.,false)==EDailyResultPlace::None);
    return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FLDHUDTriggerFeedbackTest,"Lockdown.Rules.HUDTriggerFeedback",EAutomationTestFlags::EditorContext|EAutomationTestFlags::EngineFilter)
bool FLDHUDTriggerFeedbackTest::RunTest(const FString&)
{
    // Card triggers: each new receipt once, nothing stale, oldest first; the seen serial moves past all of them.
    const TArray<FLDCardTriggerCue> Cues={{TEXT("card_hang_on"),NAME_None,1000,4},{TEXT("card_encore"),TEXT("craft_q_self"),1900,5},
        {TEXT("card_bump_reset"),NAME_None,2000,6}};
    uint32 Told=4;
    TArray<FLDCardTriggerCue> Fresh=LDHUD::FreshCardTriggers(Cues,Told,2400,1500);
    TestTrue(TEXT("Only new receipts, in order"),Fresh.Num()==2&&Fresh[0].Card==TEXT("card_encore")&&Fresh[0].Host==TEXT("craft_q_self")
        &&Fresh[1].Card==TEXT("card_bump_reset")&&Told==6);
    TestTrue(TEXT("Nothing is told twice"),LDHUD::FreshCardTriggers(Cues,Told,2400,1500).IsEmpty());
    Told=0;
    Fresh=LDHUD::FreshCardTriggers(Cues,Told,3200,1500);
    TestTrue(TEXT("A late first view tells only what is still fresh"),Fresh.Num()==2&&Fresh[0].Serial==5&&Told==6);
    // The arena's own line: strictly while the F2 cage is open on the field (Phase 4 A1).
    FLDPublicMatchView ArenaPublic;ArenaPublic.Phase=ELDMatchPhase::Development;ArenaPublic.Timeline.Stage=ELDMatchStage::Field;
    ArenaPublic.Objectives.SetNum(1);ArenaPublic.Objectives[0].Serial=2;ArenaPublic.Objectives[0].Kind=ELDObjectiveKind::Arena;
    ArenaPublic.Objectives[0].Phase=ELDObjectivePhase::Open;
    FLDOwnerPacingView Pacing;
    TestTrue(TEXT("Outside the circle: no line"),LDHUD::ArenaLine(ArenaPublic,Pacing).IsEmpty());
    Pacing.bArenaInside=true;
    TestEqual(TEXT("Alone inside nothing scores"),LDHUD::ArenaLine(ArenaPublic,Pacing),FString(TEXT("擂台：圈内无对手，不计分")));
    Pacing.bArenaRival=true;
    TestEqual(TEXT("With a rival and no damage yet"),LDHUD::ArenaLine(ArenaPublic,Pacing),FString(TEXT("擂台：你 0 伤害")));
    Pacing.ArenaDamageP2=12000;Pacing.ArenaRank=2;
    TestEqual(TEXT("The own damage and place"),LDHUD::ArenaLine(ArenaPublic,Pacing),FString(TEXT("擂台：你 120 伤害 · 第 2 名")));
    {
        // A stale owner row never draws the line once the cage has closed, in the final field or outside the field.
        FLDPublicMatchView ArenaClosed=ArenaPublic;ArenaClosed.Objectives[0].Phase=ELDObjectivePhase::Won;
        FLDPublicMatchView ArenaNone=ArenaPublic;ArenaNone.Objectives.Reset();
        FLDPublicMatchView ArenaFinal=ArenaPublic;ArenaFinal.Timeline.Stage=ELDMatchStage::FinalField;
        FLDPublicMatchView ArenaShowdown=ArenaPublic;ArenaShowdown.Showdown.bStarted=true;
        FLDPublicMatchView ArenaRest=ArenaPublic;ArenaRest.Phase=ELDMatchPhase::Rest;
        TestTrue(TEXT("No arena line once the cage is closed, absent, in the final field or outside the field"),
            LDHUD::ArenaLine(ArenaClosed,Pacing).IsEmpty()&&LDHUD::ArenaLine(ArenaNone,Pacing).IsEmpty()&&LDHUD::ArenaLine(ArenaFinal,Pacing).IsEmpty()
            &&LDHUD::ArenaLine(ArenaShowdown,Pacing).IsEmpty()&&LDHUD::ArenaLine(ArenaRest,Pacing).IsEmpty());
    }
    // D05: a charged dash reads ready while a spare charge is, counts the ready charges, and cools only once all are spent.
    LDHUD::FActionInput Input;Input.Slot=LDHUD::EActionSlot::Dash;Input.bProjected=true;Input.bHasSource=true;
    Input.ReadyAtMs=11000;Input.CooldownMs=5000;Input.Charges=2;
    LDHUD::FActionContext Context;Context.bOwnContext=true;Context.bPlaying=true;Context.bAlive=true;Context.bClock=true;Context.NowMs=1000;
    TestTrue(TEXT("Both charges spent, the dash cools toward the first one back"),LDHUD::Action(Input,Context).CooldownRemainingMs==5000);
    Input.ReadyAtMs=6000;
    const LDHUD::FActionView Spare=LDHUD::Action(Input,Context);
    TestTrue(TEXT("A spare charge reads ready with its count"),Spare.CooldownRemainingMs==0&&Spare.Charges==TEXT("1"));
    Context.NowMs=6000;
    TestTrue(TEXT("Both back, the face counts two"),LDHUD::Action(Input,Context).Charges==TEXT("2"));
    return true;
}

// P3-A 一区一职: an 84 px slot's centre shows exactly one thing (control tag > cooldown seconds > unopened rest), the cost
// corner always carries the effective cost (grey when short, never the gap), and the missing momentum shows only while a
// refused short press shakes; no gap plate or refill line remains for a plain short slot.
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FLDHUDSlotFaceZonesTest,"Lockdown.Rules.HUDSlotFaceZones",EAutomationTestFlags::EditorContext|EAutomationTestFlags::EngineFilter)
bool FLDHUDSlotFaceZonesTest::RunTest(const FString& Parameters)
{
    using ECentre=LDHUD::ESlotCentre;
    using ECorner=LDHUD::ESlotCorner;
    LDHUD::FActionInput In;In.Slot=LDHUD::EActionSlot::Q;In.bProjected=true;In.bHasSource=true;In.Name=TEXT("肘击");In.MomentumCostP2=4500;
    LDHUD::FActionContext Ctx;Ctx.KeyLabel=TEXT("Q");Ctx.bOwnContext=true;Ctx.bPlaying=true;Ctx.bAlive=true;Ctx.bClock=true;Ctx.NowMs=1000;
    Ctx.bMomentumKnown=true;Ctx.MomentumP2=10000;
    const LDHUD::FSlotFace Ready=LDHUD::SlotFace(LDHUD::Action(In,Ctx),FString(),-1.);
    TestTrue(TEXT("A ready slot keeps its centre clear and its effective cost in the corner"),
        Ready.Centre==ECentre::None&&Ready.CentreText.IsEmpty()&&Ready.Corner==ECorner::Cost&&Ready.CornerText==TEXT("45")&&!Ready.bDimmed);
    LDHUD::FActionInput Cooling=In;Cooling.ReadyAtMs=4200;Cooling.CooldownMs=5000;
    const LDHUD::FSlotFace Cool=LDHUD::SlotFace(LDHUD::Action(Cooling,Ctx),FString(),-1.);
    TestTrue(TEXT("A cooling slot shows its seconds in the centre"),Cool.Centre==ECentre::Cooldown&&Cool.CentreText==TEXT("3.2")&&Cool.EdgeSeconds.IsEmpty());
    LDHUD::FActionInput Rooted=Cooling;Rooted.bControlled=true;
    FLDCombatStatusView Silence;Silence.StatusId=uint8(ELDDemoStatusId::Silence);Silence.ControlBlocks=uint8(ELDCombatControlBlock::Cast);
    Rooted.ControlLabel=LDHUD::ControlStatusBadge({Silence},uint8(ELDCombatControlBlock::Cast));
    const LDHUD::FSlotFace Held=LDHUD::SlotFace(LDHUD::Action(Rooted,Ctx),FString(TEXT("R1")),-1.);
    TestTrue(TEXT("The specific control tag outranks the cooldown, whose seconds stand beside it on the centre row"),
        Held.Centre==ECentre::Control&&Held.CentreText==TEXT("沉默")&&Held.EdgeSeconds==TEXT("3.2"));
    // The order holds for any mix (a view built directly: an unopened rest under a cooldown).
    LDHUD::FActionView Mixed;Mixed.CooldownRemainingMs=1000;Mixed.Countdown=TEXT("1.0");
    TestTrue(TEXT("Cooldown seconds outrank an unopened rest"),LDHUD::SlotFace(Mixed,TEXT("R2"),-1.).Centre==ECentre::Cooldown);
    LDHUD::FActionInput Empty=In;Empty.bHasSource=false;Empty.MomentumCostP2=0;
    const LDHUD::FSlotFace Unopened=LDHUD::SlotFace(LDHUD::Action(Empty,Ctx),FString(TEXT("R1")),-1.);
    TestTrue(TEXT("A slot not open yet names its rest in the centre"),Unopened.Centre==ECentre::Unopened&&Unopened.CentreText==TEXT("R1")
        &&Unopened.Corner==ECorner::None);
    // Short of momentum: the whole slot dims and the corner keeps the cost in grey; no "差N" in the plain state.
    LDHUD::FActionContext Short=Ctx;Short.MomentumP2=1000;
    const LDHUD::FActionView ShortView=LDHUD::Action(In,Short);
    const LDHUD::FSlotFace Waiting=LDHUD::SlotFace(ShortView,FString(),-1.);
    TestTrue(TEXT("A short slot dims as a whole with its grey cost and a clear centre"),Waiting.bDimmed&&Waiting.Corner==ECorner::CostShort
        &&Waiting.CornerText==TEXT("45")&&Waiting.Centre==ECentre::None&&ShortView.Gap==TEXT("差35"));
    TestTrue(TEXT("Nothing in the plain short state reads the gap"),!Waiting.CornerText.Contains(TEXT("差"))&&!Waiting.CentreText.Contains(TEXT("差")));
    const LDHUD::FSlotFace Shaking=LDHUD::SlotFace(ShortView,FString(),.2);
    TestTrue(TEXT("Only during the refused press's shake does the corner flash the gap"),Shaking.Corner==ECorner::Gap&&Shaking.CornerText==TEXT("差35")
        &&Shaking.Centre==ECentre::None);
    TestTrue(TEXT("Once the shake ends the corner reads the cost again"),
        LDHUD::SlotFace(ShortView,FString(),LDHUD::SlotRefusalShakeSeconds).Corner==ECorner::CostShort);
    TestTrue(TEXT("A shake of a slot that is not short never shows a gap"),LDHUD::SlotFace(LDHUD::Action(In,Ctx),FString(),.2).Corner==ECorner::Cost);

    // The face's fixed zones (combat HUD slot overlap fix): on the 84 px slot's 80 px face the element badge, the charges,
    // the centre, the emblem and the cost never overlap, so no mix of states can stack them, but for one approved pair: the
    // main card's emblem takes nearly half the face and lies under the centre band's item and the cooldown mask. The centre
    // band is tall enough for the cooldown figure.
    constexpr float Rule=2.f,FaceSide=84.f-2.f*Rule;
    const LDHUD::FSlotFaceLayout Layout=LDHUD::SlotFaceLayout(FaceSide,Rule);
    const auto Overlaps=[](const FBox2D& A,const FBox2D& B){return A.Min.X<B.Max.X&&B.Min.X<A.Max.X&&A.Min.Y<B.Max.Y&&B.Min.Y<A.Max.Y;};
    const TPair<const TCHAR*,FBox2D> Zones[]={{TEXT("element"),Layout.Element},{TEXT("charge"),Layout.Charge},{TEXT("centre"),Layout.Centre},
        {TEXT("emblem"),Layout.Emblem},{TEXT("cost"),Layout.Cost}};
    FString Clashes,Outside;
    const int32 ZoneCount=int32(UE_ARRAY_COUNT(Zones));
    for(int32 A=0;A<ZoneCount;++A)
    {
        const FBox2D& Box=Zones[A].Value;
        if(!(Box.Min.X>=0.&&Box.Min.Y>=0.&&Box.Max.X<=FaceSide&&Box.Max.Y<=FaceSide&&Box.Max.X>Box.Min.X&&Box.Max.Y>Box.Min.Y)){Outside+=Zones[A].Key;}
        for(int32 B=A+1;B<ZoneCount;++B)
        {
            const bool bEmblemUnderCentre=Zones[A].Value==Layout.Centre&&Zones[B].Value==Layout.Emblem;
            if(!bEmblemUnderCentre&&Overlaps(Box,Zones[B].Value)){Clashes+=FString::Printf(TEXT("%s/%s "),Zones[A].Key,Zones[B].Key);}
        }
    }
    TestTrue(TEXT("Every zone lies on the face with an area: ")+Outside,Outside.IsEmpty());
    TestTrue(TEXT("No two zones of the face overlap: ")+Clashes,Clashes.IsEmpty());
    TestTrue(TEXT("The centre band holds the cooldown figure and spans the face between the corner rows"),
        Layout.Centre.GetSize().Y>=LDHUD::SlotCooldownFontPx&&Layout.Centre.GetSize().Y>=LDHUD::SlotControlFontPx
        &&Layout.Centre.Min.Y>=Layout.Element.Max.Y&&Layout.Centre.Min.Y>=Layout.Charge.Max.Y
        &&Layout.Centre.Max.Y<=Layout.Cost.Min.Y);
    TestTrue(TEXT("The main card's emblem stands in the bottom-left corner, at least 44% of the face a side"),
        Layout.Emblem.Min.X<=.01&&Layout.Emblem.Max.Y>=FaceSide-.01&&Layout.Emblem.GetSize().X>=FaceSide*.44&&Layout.Emblem.GetSize().Y>=FaceSide*.44);
    const FBox2D Slot(FVector2D(-Rule,-Rule),FVector2D(FaceSide+Rule,FaceSide+Rule));
    const FBox2D& Capsule=Layout.DashCancelCapsule;
    TestTrue(TEXT("The dash cancel callout stands above the slot's outer edge, centred over it"),
        Capsule.Max.Y<=Slot.Min.Y-LDHUD::DashCancelCapsuleGap+.01&&!Overlaps(Capsule,Slot)
        &&FMath::IsNearlyEqual(Capsule.GetCenter().X,Slot.GetCenter().X,.01)&&Capsule.Min.X>=Slot.Min.X&&Capsule.Max.X<=Slot.Max.X);
    bool bClear=true;
    for(const TPair<const TCHAR*,FBox2D>& Zone:Zones){bClear&=!Overlaps(Capsule,Zone.Value);}
    TestTrue(TEXT("The dash cancel callout covers no zone of the face"),bClear);
    return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FLDHUDSlotRefusalShakeTest,"Lockdown.Rules.HUDSlotRefusalShake",EAutomationTestFlags::EditorContext|EAutomationTestFlags::EngineFilter)
bool FLDHUDSlotRefusalShakeTest::RunTest(const FString& Parameters)
{
    auto* HUD=NewObject<ULDHUD>();
    HUD->ActionSlots.SetNum(4);
    HUD->bLaneInCombat=true;
    FLDCombatActionReceipt Refused;Refused.Generation=4;Refused.Life=1;Refused.Origin=ELDCombatRequestOrigin::Direct;
    Refused.DirectSequence=71;Refused.Entry=ELDCombatEntry::Q;Refused.Phase=ELDCombatPhase::Rejected;Refused.Reject=ELDCombatReject::MomentumShort;
    HUD->ShowSkillRefusal(Refused,0,TEXT("Q"),{},50.);
    const FLDHUDActionSlot& Short=HUD->ActionSlots[0];
    TestTrue(TEXT("A momentum refusal shakes the slot for SlotRefusalShakeSeconds and flashes its gap meanwhile"),
        Short.ShakeAt==50.&&FMath::IsNearlyEqual(Short.ShakeSeconds,LDHUD::SlotRefusalShakeSeconds)&&Short.GapShakeAt==50.);
    TestEqual(TEXT("A momentum refusal starts the red ring alongside the shake"),Short.RejectedAt,50.);
    Refused.DirectSequence=72;Refused.Entry=ELDCombatEntry::W;Refused.Reject=ELDCombatReject::Cooldown;
    HUD->ShowSkillRefusal(Refused,1,TEXT("W"),{},51.);
    TestTrue(TEXT("A cooldown refusal shakes its slot but opens no gap flash"),HUD->ActionSlots[1].GapShakeAt<0.&&HUD->ActionSlots[1].ShakeAt==51.);
    return true;
}

// P3-A 顶栏: the final's 36 px broadcast spine and the 46 px compact target card under it stay within 88 px together and
// never overlap; without the spine the card takes the safe top. The card keeps only key public states, never a status wall.
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FLDHUDTopStackTest,"Lockdown.Rules.HUDTopStack",EAutomationTestFlags::EditorContext|EAutomationTestFlags::EngineFilter)
bool FLDHUDTopStackTest::RunTest(const FString& Parameters)
{
    const LDHUD::FTopStack Final=LDHUD::TopStack(true,22.f);
    TestTrue(TEXT("Spine and card stand within 88 px of the safe top"),Final.SpineTop==22.f&&Final.CardBottom-Final.SpineTop<=88.f);
    TestTrue(TEXT("The spine is 36 px and the card 46 px, the card under the spine"),
        FMath::IsNearlyEqual(Final.SpineBottom-Final.SpineTop,36.f)&&FMath::IsNearlyEqual(Final.CardBottom-Final.CardTop,46.f)&&Final.CardTop>=Final.SpineBottom);
    const LDHUD::FTopStack Field=LDHUD::TopStack(false,22.f);
    TestTrue(TEXT("Without the spine the card takes the safe top"),Field.CardTop==22.f&&FMath::IsNearlyEqual(Field.CardBottom,68.f));
    // Key states: hard controls first, then 架招 and the public short windows, at most the budget, one "+N" for the rest.
    using FChip=LDHUD::FObservedCard::FStatusChip;
    LDHUD::FObservedCard Card;
    const auto Add=[&Card](ELDDemoStatusId Id,bool bPositive,bool bControl,const TCHAR* Tip)
    {FChip& Chip=Card.StatusChips.AddDefaulted_GetRef();Chip.StatusId=uint8(Id);Chip.bPositive=bPositive;Chip.bControl=bControl;Chip.Tip=Tip;};
    Add(ELDDemoStatusId::Burn,false,false,TEXT("烫"));
    Add(ELDDemoStatusId::Wet,false,false,TEXT("湿"));
    Add(ELDDemoStatusId::Shield,true,false,TEXT("盾"));
    Add(ELDDemoStatusId::Braced,true,false,TEXT("架招"));
    Add(ELDDemoStatusId::Slow,false,false,TEXT("减速"));
    Add(ELDDemoStatusId::Stun,false,true,TEXT("眩晕"));
    Card.CueFlags=LDObservation::ControlImmune;
    const TArray<FChip> Keys=LDHUD::KeyStatusChips(Card,3);
    if(TestEqual(TEXT("Three key states and one fold"),Keys.Num(),4))
    {
        TestTrue(TEXT("The hard control leads, then 架招, then 免控"),Keys[0].Tip==TEXT("眩晕")&&Keys[1].Tip==TEXT("架招")&&Keys[2].Tip==TEXT("免控"));
        TestTrue(TEXT("Every other status folds into one +N square that names them all"),Keys[3].bFolded&&Keys[3].Glyph==TEXT("+4")
            &&Keys[3].Tip.Contains(TEXT("烫"))&&Keys[3].Tip.Contains(TEXT("湿"))&&Keys[3].Tip.Contains(TEXT("盾"))&&Keys[3].Tip.Contains(TEXT("减速")));
    }
    LDHUD::FObservedCard Plain;
    {FChip& Chip=Plain.StatusChips.AddDefaulted_GetRef();Chip.StatusId=uint8(ELDDemoStatusId::Burn);Chip.bPositive=false;Chip.Tip=TEXT("烫");}
    const TArray<FChip> Folded=LDHUD::KeyStatusChips(Plain,3);
    TestTrue(TEXT("A target without a key state shows only the +N square"),Folded.Num()==1&&Folded[0].bFolded&&Folded[0].Glyph==TEXT("+1"));
    TestTrue(TEXT("No status, no square"),LDHUD::KeyStatusChips(LDHUD::FObservedCard(),3).IsEmpty());
    // SC-06: the card's milestone pills read only the public top tiers; a camp has none.
    FLDObservedUnitView Rival;Rival.Kind=ELDObservedUnitKind::Contender;Rival.AuthorizedFieldMask=LDObservation::Level|LDObservation::Health;
    Rival.Level=9;Rival.MilestoneTopMask=1u;Rival.Health.MaxP2=10000;Rival.Health.CurrentP2=5000;Rival.ShieldBar=51;
    const LDHUD::FObservedCard Seen=LDHUD::ObservedCard(Rival,TEXT("玩家甲"),nullptr,0.);
    TestTrue(TEXT("A contender's held top tier is a gold pill by name"),Seen.TopMilestones.Num()==1
        &&Seen.TopMilestones[0]==LDHUD::MilestoneName(ELDMilestoneStat(0),LDMilestones::TopTier));
    TestTrue(TEXT("The fallback bar carries the public shield share"),FMath::IsNearlyEqual(Seen.Shield,.2f,.01f));
    FLDObservedUnitView Camp=Rival;Camp.Kind=ELDObservedUnitKind::CampMember;
    TestTrue(TEXT("A camp member has no milestone pills"),LDHUD::ObservedCard(Camp,FString(),nullptr,0.).TopMilestones.IsEmpty());
    return true;
}
#endif

namespace
{
// HudDecimal's text (two decimals, trailing zeros dropped), for the sheet's expected strings.
FString SheetDecimal(double Value)
{
    FString Text=FString::Printf(TEXT("%.2f"),Value);
    while(Text.EndsWith(TEXT("0"))){Text.LeftChopInline(1);}
    if(Text.EndsWith(TEXT("."))){Text.LeftChopInline(1);}
    return Text;
}
double SheetValue(const FLDDemoRational& Value){return Value.Denominator>0?double(Value.Numerator)/double(Value.Denominator):0.;}
// A level-8 own view over the approved catalog: two points in every stat and one installed body card naming a stat.
FLDProgressionView SheetView(const FLDDemoContentDefinitions& Content)
{
    FLDProgressionView View;View.bValid=true;View.Generation=1;View.Life=1;View.LifePhase=ELDLifePhase::Alive;View.Level=8;View.MaxLevel=18;
    View.CatalogDigest=Content.Identity.Root;
    for(const FLDDemoStatDefinition* Stat:Content.StatsInDesignOrder()){View.StatPoints.Add({FName(*Stat->Id),2});}
    for(const FLDDemoCardDefinition& Card:Content.Cards)
    {
        if(Card.Form!=ELDCardForm::Body||LDHUD::CardStatId(&Content,FName(*Card.Id)).IsEmpty()){continue;}
        FLDCardInstanceView& Owned=View.Cards.AddDefaulted_GetRef();Owned.Serial=1;Owned.DefinitionId=FName(*Card.Id);Owned.Target.Kind=ELDCardTargetKind::Body;
        break;
    }
    return View;
}
// The owner view's attribute rows of a projection.
TArray<FLDCombatAttributeRowView> SheetRows(const FLDAttributeProjection& Projection)
{
    TArray<FLDCombatAttributeRowView> Rows;
    for(const FLDAttributeContributions& Each:Projection.Contributions)
    {
        FLDCombatAttributeRowView& Row=Rows.AddDefaulted_GetRef();Row.Attribute=uint8(Each.Attribute);Row.Base=Each.Base;Row.Level=Each.LevelGrowth.Flat;
        Row.Final=Each.Final;Row.bClamped=Each.bClamped;
    }
    return Rows;
}
FLDCombatPreviewBonus SheetBonus(ELDDemoBonusStat Stat,int64 Amount,FName Source,int64 ExpiresAtMs)
{
    FLDCombatPreviewBonus Row;FLDDemoStatBonus Bonus;Bonus.Stat=Stat;Bonus.Amount=Amount;
    Row.Stats={Bonus};Row.SourceDefinition=Source;Row.ExpiresAtMs=ExpiresAtMs;
    return Row;
}
}
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FLDHUDStatSheetTest,"Lockdown.Rules.HUDStatSheet",EAutomationTestFlags::EditorContext|EAutomationTestFlags::EngineFilter)
bool FLDHUDStatSheetTest::RunTest(const FString& Parameters)
{
    // PV-03: the 属性 sheet's permanent values are the build projection's, every source's share adding up to them; its
    // current values are the owner view's, the difference is the temporary share, named with its time left; a clamp says so;
    // the resistance and attack-speed lines read the tactical rules.
    TSharedPtr<const FLDDemoContentSnapshot> Catalog;
    if(!LDTestApprovedFixture::Read(*this,Catalog)){return false;}
    const FLDDemoContentDefinitions& Content=Catalog->Get();
    LDTestApprovedDisplay::FScopedTable Table;if(!Table.RegisterApproved(*this,Content)){return false;}
    using A=ELDProjectedAttribute;
    using S=LDHUD::EStatSource;
    const FLDProgressionView View=SheetView(Content);
    FLDAttributeProjection Permanent;
    if(!TestTrue(TEXT("The own build projects"),LDHUD::PermanentProjection(*Catalog,View,nullptr,Permanent))){return false;}
    const FLDAttributeProjectionResult Direct=LDCombatSourceRules::ProjectBuildInput(
        LDProgression::CombatProjectionInput(&Content,LDProgression::BuildFromView(Content,View)),*Catalog);
    if(!TestTrue(TEXT("The combat projection input projects"),Direct.IsSuccess())){return false;}
    const auto RowOf=[](const LDHUD::FStatSheet& Sheet,A Attribute)
    {return Sheet.Rows.FindByPredicate([Attribute](const LDHUD::FStatSheetRow& Row){return Row.Attribute==uint8(Attribute);});};
    const auto Unit=[](A Attribute){return Attribute==A::CritChance?100.:Attribute==A::AttackSpeed?60.:Attribute==A::AttackRange||Attribute==A::MoveSpeed?.01:1.;};
    const auto Sum=[](const LDHUD::FStatSheetRow& Row,bool bTemporary)
    {
        double Total=0.;
        for(int32 Index=0;Index<int32(S::Count);++Index){if(bTemporary||Index!=int32(S::Temporary)){Total+=Row.Segments[Index];}}
        return Total;
    };
    const auto Near=[](double A0,double B0){return FMath::IsNearlyEqual(A0,B0,1e-6*FMath::Max(1.,FMath::Abs(B0)));};
    const int64 Now=100000;
    FLDCombatOwnerView Owner;Owner.Generation=1;Owner.Life=1;Owner.bHasBody=true;Owner.AsOfMs=Now;Owner.Revision=1;Owner.Attributes=SheetRows(Permanent);
    {
        const LDHUD::FStatSheet Sheet=LDHUD::StatSheet(*Catalog,View,&Owner,Owner.Attributes,Now);
        TestTrue(TEXT("The sheet lists every projected attribute"),Sheet.bValid
            &&Algo::CountIf(Sheet.Rows,[](const LDHUD::FStatSheetRow& Row){return Row.Extra==LDHUD::EStatExtra::None;})==int32(A::Count));
        bool bCards=false;
        for(const LDHUD::FStatSheetRow& Row:Sheet.Rows)
        {
            if(Row.Extra!=LDHUD::EStatExtra::None){continue;}
            const double Want=SheetValue(Direct.Value->Contributions[Row.Attribute].Final)*Unit(A(Row.Attribute));
            TestTrue(Row.Name+TEXT(": the permanent value is the build projection's final"),Near(Row.Permanent,Want));
            TestTrue(Row.Name+TEXT(": the sources add up to the permanent value"),Near(Sum(Row,false),Row.Permanent));
            TestTrue(Row.Name+TEXT(": no temporary share without a temporary term"),!Row.bTemporary&&Row.Segments[int32(S::Temporary)]==0.);
            bCards|=Row.Segments[int32(S::Cards)]>0.;
        }
        TestTrue(TEXT("An installed card's point shows as the 牌 share"),bCards);
        const LDHUD::FStatSheetRow* Speed=RowOf(Sheet,A::AttackSpeed);
        if(TestNotNull(TEXT("The sheet has attack speed"),Speed)&&Content.Parameters.AttackSpeedPerLevelBp>0)
        {
            TestTrue(TEXT("Attack speed's level term reads as a percentage"),
                Speed->Steps.ContainsByPredicate([](const LDHUD::FStatSheetStep& Step){return Step.Source==S::Level&&Step.Value.EndsWith(TEXT("%"));}));
        }
        if(Speed)
        {
            FLDBasicTimingInput Timing;Timing.BaseAttackSpeed=Content.Parameters.AttackSpeed.Base;Timing.CurrentAttackSpeed=Permanent.Final.AttackSpeed;
            Timing.BaseWindupMs=Content.Parameters.BasicAttackWindupMs;
            const FLDBasicTimingResult Basic=LDTactical::EvaluateBasicTiming(Timing,*Catalog);
            if(TestTrue(TEXT("The basic timing evaluates"),Basic.IsSuccess()))
            {
                TestEqual(TEXT("The attack interval and windup are LDTactical::EvaluateBasicTiming's"),Speed->PermanentSub,
                    FString::Printf(TEXT("间隔 %s 秒 · 前摇 %s 秒"),*SheetDecimal(double(Basic.Value->IntervalMs)/1000.),
                        *SheetDecimal(double(Basic.Value->WindupMs)/1000.)));
            }
        }
        if(const LDHUD::FStatSheetRow* Resist=RowOf(Sheet,A::Resist))
        {
            FLDDamageEvaluationInput Hit;Hit.Definition.Emplace(1000000,0,0);Hit.HitClass=ELDCombatHitClass::Ability;Hit.bCritical=false;
            Hit.TargetResistanceP2=Permanent.Final.ResistP2;Hit.TargetHPP2=Content.Parameters.MaxHP.MaxP2;Hit.TargetShieldP2=0;Hit.bTargetProtected=false;
            const FLDDamageEvaluationResult Dealt=LDTactical::EvaluateDamage(Hit,*Catalog);
            if(TestTrue(TEXT("A hit on that resistance evaluates"),Dealt.IsSuccess()))
            {
                TestEqual(TEXT("The damage cut is the one LDTactical::EvaluateDamage applies"),Resist->PermanentSub,
                    FString::Printf(TEXT("受到伤害 −%d%%"),int32(FMath::RoundToInt(100.*(1.-double(Dealt.Value->DamageP2)/1000000.)))));
                TestTrue(TEXT("The resistance note states the current cut: ")+Resist->Note,
                    Resist->Note.EndsWith(FString::Printf(TEXT("，现在 %d%%"),int32(FMath::RoundToInt(100.*(1.-double(Dealt.Value->DamageP2)/1000000.))))));
            }
        }
        if(const LDHUD::FStatSheetRow* Haste=RowOf(Sheet,A::CooldownHaste))
        {
            TestTrue(TEXT("The haste note states the cooldown formula and the current cut: ")+Haste->Note,
                Haste->Note.Contains(TEXT("冷却 = 原冷却 × "))&&Haste->Note.EndsWith(TEXT("，现在 −")+Haste->CurrentText));
        }
    }
    // Temporary: +20 攻击力 from a named card (4 s left), +10 from an unnamed source (1.5 s) and +20% 移速 from the airdrop (6 s);
    // the authority's ApplyTemporary makes the current rows.
    const FLDDemoCardDefinition* Named=Content.Cards.FindByPredicate([&Content](const FLDDemoCardDefinition& Card){return Content.FindDisplay(Card.Id)!=nullptr;});
    if(!TestNotNull(TEXT("A card has a display name"),Named)){return false;}
    const FString NamedName=LDHUD::ContentName(&Content,Named->Id);
    Owner.PreviewBonuses={SheetBonus(ELDDemoBonusStat::ADFlat,2000,FName(*Named->Id),Now+4000),SheetBonus(ELDDemoBonusStat::ADFlat,1000,FName(TEXT("rune_damage")),Now+1500),
        SheetBonus(ELDDemoBonusStat::MoveSpeedBonusRatio,2000,FName(TEXT("airdrop_move_speed")),Now+6000)};
    FLDTemporaryAttributeTerms Terms;
    for(const FLDCombatPreviewBonus& Each:Owner.PreviewBonuses){Terms.Bonuses.Append(Each.Stats);}
    const FLDAttributeProjectionResult Applied=LDAttributeProjection::ApplyTemporary(Permanent,Terms,*Catalog);
    if(!TestTrue(TEXT("The temporary terms apply"),Applied.IsSuccess())){return false;}
    Owner.Attributes=SheetRows(Applied.Value.GetValue());++Owner.Revision;
    {
        const LDHUD::FStatSheet Sheet=LDHUD::StatSheet(*Catalog,View,&Owner,Owner.Attributes,Now);
        const LDHUD::FStatSheetRow* AD=RowOf(Sheet,A::AD);
        const LDHUD::FStatSheetRow* Move=RowOf(Sheet,A::MoveSpeed);
        const LDHUD::FStatSheetRow* HP=RowOf(Sheet,A::MaxHP);
        if(!TestTrue(TEXT("The sheet has 攻击力, 移速 and 生命上限"),AD&&Move&&HP)){return false;}
        TestTrue(TEXT("攻击力 is current +30 over its permanent value, shown apart"),AD->bTemporary&&FMath::IsNearlyEqual(AD->Current-AD->Permanent,30.,.011)
            &&AD->CurrentText!=AD->PermanentText);
        TestTrue(TEXT("The bar with its temporary share adds up to the current value"),Near(Sum(*AD,true),AD->Current));
        TestTrue(TEXT("移速 is raised for now; 生命上限 is not"),Move->bTemporary&&Move->Current>Move->Permanent&&!HP->bTemporary);
        TestTrue(TEXT("The strip names each source with its time left"),Sheet.Temporary.Num()==3&&Sheet.Temporary[0].Name==NamedName
            &&Sheet.Temporary[0].LeftMs==4000&&Sheet.Temporary[1].Name==TEXT("临时加成")&&Sheet.Temporary[2].Name==LDTerms::Airdrop);
        int32 TemporarySteps=0;
        for(const LDHUD::FStatSheetStep& Step:AD->Steps){TemporarySteps+=Step.Source==S::Temporary&&!Step.bTotal?1:0;}
        TestEqual(TEXT("Two overlapping 攻击力 bonuses are two steps"),TemporarySteps,2);
        TestTrue(TEXT("The named one says when it ends"),AD->Steps.ContainsByPredicate([&NamedName](const LDHUD::FStatSheetStep& Step)
            {return Step.Label.Contains(NamedName)&&Step.Label.Contains(TEXT("4 秒后消失"))&&Step.Value==TEXT("+20");}));
        TestTrue(TEXT("The waterfall ends with 现在"),AD->Steps.Last().bTotal&&AD->Steps.Last().Label==TEXT("现在")&&AD->Steps.Last().Value==AD->CurrentText);
    }
    // After expiry the owner view is back on the permanent values: no temporary share, step or strip entry remains.
    Owner.Attributes=SheetRows(Permanent);++Owner.Revision;
    {
        const LDHUD::FStatSheet Sheet=LDHUD::StatSheet(*Catalog,View,&Owner,Owner.Attributes,Now+7000);
        TestTrue(TEXT("Nothing temporary is left after expiry"),Sheet.Temporary.IsEmpty()&&Algo::AllOf(Sheet.Rows,[](const LDHUD::FStatSheetRow& Row)
            {return !Row.bTemporary&&Row.Segments[int32(S::Temporary)]==0.&&!Row.Steps.ContainsByPredicate([](const LDHUD::FStatSheetStep& Step){return Step.Source==S::Temporary;});}));
    }
    // A clamp: a thousand points in the attack-speed stat hold it at the catalog maximum, and the waterfall says so.
    {
        const FLDDemoStatDefinition* const* Fast=Content.StatsInDesignOrder().FindByPredicate([](const FLDDemoStatDefinition* Stat)
            {return Stat->PerPoint.ContainsByPredicate([](const FLDDemoStatBonus& Bonus){return Bonus.Stat==ELDDemoBonusStat::AttackSpeedBonusRatio;});});
        if(TestNotNull(TEXT("A stat raises attack speed"),Fast))
        {
            FLDProgressionView Many=View;
            for(FLDStatPointsView& Entry:Many.StatPoints){if(Entry.StatId==FName(*(*Fast)->Id)){Entry.Points=1000;}}
            const LDHUD::FStatSheet Sheet=LDHUD::StatSheet(*Catalog,Many,nullptr,{},Now);
            const LDHUD::FStatSheetRow* Speed=RowOf(Sheet,A::AttackSpeed);
            TestTrue(TEXT("Attack speed stops at its maximum, its sources scaled to it, and the waterfall names the cap"),Speed&&Speed->bClamped
                &&Near(Speed->Permanent,SheetValue(Content.Parameters.AttackSpeed.Max)*60.)&&Near(Sum(*Speed,false),Speed->Permanent)
                &&Speed->Steps.ContainsByPredicate([](const LDHUD::FStatSheetStep& Step){return Step.bTotal&&Step.Label.Contains(TEXT("已到上限"));}));
        }
    }
    // Lifesteal and thorns rows: only while installed cards provide them, their shares as the runtime sums them.
    {
        const auto Extra=[](const LDHUD::FStatSheet& Sheet,LDHUD::EStatExtra Kind)
        {return Sheet.Rows.FindByPredicate([Kind](const LDHUD::FStatSheetRow& Row){return Row.Extra==Kind;});};
        const auto BodyCardWith=[&Content](ELDDemoEffectOp Op)
        {
            return Content.Cards.FindByPredicate([Op](const FLDDemoCardDefinition& Card)
            {return Card.Form==ELDCardForm::Body&&Card.Effects.ContainsByPredicate([Op](const FLDDemoEffectDefinition& Each){return Each.GetOp()==Op;});});
        };
        const auto RatioOf=[](const FLDDemoCardDefinition& Card,ELDDemoEffectOp Op)
        {
            int64 Bp=0;
            for(const FLDDemoEffectDefinition& Each:Card.Effects){if(Each.GetOp()==Op){Bp+=Each.RatioBp;}}
            return Bp;
        };
        FLDProgressionView Bare=View;Bare.Cards.Reset();
        const LDHUD::FStatSheet Plain=LDHUD::StatSheet(*Catalog,Bare,nullptr,{},Now);
        TestTrue(TEXT("Without such cards there is no lifesteal or thorns row"),
            !Extra(Plain,LDHUD::EStatExtra::Lifesteal)&&!Extra(Plain,LDHUD::EStatExtra::Thorns));
        const FLDDemoCardDefinition* Leech=BodyCardWith(ELDDemoEffectOp::Lifesteal);
        const FLDDemoCardDefinition* Spiky=BodyCardWith(ELDDemoEffectOp::Thorns);
        if(TestNotNull(TEXT("A body card steals life"),Leech)&&TestNotNull(TEXT("A body card reflects"),Spiky))
        {
            FLDProgressionView Held=Bare;
            uint16 Serial=0;
            for(const FLDDemoCardDefinition* Card:{Leech,Spiky})
            {
                FLDCardInstanceView& Owned=Held.Cards.AddDefaulted_GetRef();Owned.Serial=++Serial;Owned.DefinitionId=FName(*Card->Id);
                Owned.Target.Kind=ELDCardTargetKind::Body;
            }
            FLDAttributeProjection HeldProjection;
            const bool bProjects=LDHUD::PermanentProjection(*Catalog,Held,nullptr,HeldProjection);
            const LDHUD::FStatSheet Sheet=LDHUD::StatSheet(*Catalog,Held,nullptr,{},Now);
            const LDHUD::FStatSheetRow* Steal=Extra(Sheet,LDHUD::EStatExtra::Lifesteal);
            const LDHUD::FStatSheetRow* Reflect=Extra(Sheet,LDHUD::EStatExtra::Thorns);
            // Phase 2E 揍人续命 heals a share of max HP on the third punch, not a share of the damage: it adds no lifesteal row.
            TestTrue(TEXT("揍人续命 leaves no damage lifesteal row"),bProjects&&!Steal&&RatioOf(*Leech,ELDDemoEffectOp::Lifesteal)==0);
            const int64 PerPointBp=RatioOf(*Spiky,ELDDemoEffectOp::IronHedgehog);
            const int64 WantBp=RatioOf(*Spiky,ELDDemoEffectOp::Thorns)+PerPointBp*(FMath::Max<int64>(HeldProjection.Final.ResistP2,0)/100);
            TestTrue(TEXT("The thorns row adds the per-resistance share at the current resistance"),bProjects&&Reflect&&Reflect->Group==0
                &&FMath::IsNearlyEqual(Reflect->Permanent,double(WantBp)/100.)&&(PerPointBp==0||Reflect->PermanentSub.Contains(LDTerms::Resist)));
        }
    }
    return true;
}
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FLDHUDPermanentNumbersTest,"Lockdown.Rules.HUDPermanentNumbers",EAutomationTestFlags::EditorContext|EAutomationTestFlags::EngineFilter)
bool FLDHUDPermanentNumbersTest::RunTest(const FString& Parameters)
{
    // PV-04: a damage total is the server's exact sum floored once (not each share truncated); the line under it names what a
    // hit still multiplies by. The skill bar keeps the current numbers, tags a temporary damage and gives the permanent one.
    {
        FLDDemoContentDefinitions Content;
        Content.Parameters.CritMultiplierBp=20000;Content.Formulas.ResistanceScaleP2=10000;
        FLDDemoCardDefinition Card;Card.Id=TEXT("test_exact_hit");Card.Form=ELDCardForm::Build;
        FLDDemoEffectDefinition Hit;Hit.Opcode=uint16(ELDDemoEffectOp::Damage);Hit.ADRatioBp=5000;Hit.APRatioBp=5000;
        Card.Effects={Hit};Content.Cards.Add(Card);
        LDHUD::FCardStats Stats;Stats.Level=1;Stats.ADP2=10101;Stats.APP2=10101;Stats.CritChanceBp=460;
        const int64 Share=10101/10000*5000+10101%10000*5000/10000;
        const int64 Exact=LDHUD::DamagePackageP2(Hit,Stats,false,false);
        TestEqual(TEXT("Two half shares of 101.01 floor once to 101.01"),Exact,int64(10101));
        TestEqual(TEXT("Truncating each share would lose one P2"),2*Share,Exact-1);
        const LDHUD::FCardFormula Formula=HudFullFormula(&Content,FName(TEXT("test_exact_hit")),Stats,1);
        TestTrue(TEXT("The damage line's total is the exact one"),Formula.Lines.Num()>=1
            &&Formula.Lines[0].StartsWith(FString(TEXT("伤害 "))+LDHUD::DamageText(Exact)+TEXT(" = ")));
    }
    TSharedPtr<const FLDDemoContentSnapshot> Catalog;
    if(!LDTestApprovedFixture::Read(*this,Catalog)){return false;}
    const FLDDemoContentDefinitions& Content=Catalog->Get();
    LDTestApprovedDisplay::FScopedTable Table;if(!Table.RegisterApproved(*this,Content)){return false;}
    const FName SkillId(TEXT("craft_q_targeted"));
    const FLDDemoAbilityDefinition* Ability=Content.Abilities.FindByPredicate([](const FLDDemoAbilityDefinition& Each){return Each.Id==TEXT("craft_q_targeted");});
    if(!TestNotNull(TEXT("The catalog has the targeted Q"),Ability)){return false;}
    FLDProgressionView Build;Build.bValid=true;Build.Generation=1;Build.Life=1;Build.Level=5;Build.CatalogDigest=Content.Identity.Root;
    FLDActiveSlotView SlotQ;SlotQ.Slot=0;SlotQ.DefinitionId=SkillId;Build.Actives={SlotQ};
    FLDCombatOwnerView Own;Own.Generation=1;Own.Life=1;Own.bHasBody=true;Own.AsOfMs=5000;
    Own.Attributes=LDHUD::PermanentAttributes(*Catalog,Build,nullptr);
    if(!TestFalse(TEXT("The build has permanent rows"),Own.Attributes.IsEmpty())){return false;}
    LDHUD::FActionInput In;In.Slot=LDHUD::EActionSlot::Q;In.bProjected=true;In.bHasSource=true;
    In.DefinitionId=SkillId;In.Name=LDHUD::ContentName(&Content,SkillId.ToString());
    In.MomentumCostP2=Ability->Values.MomentumCostP2;In.CooldownMs=Ability->Values.CooldownMs;In.NextCooldownMs=Ability->Values.CooldownMs;
    LDHUD::FActionContext Ctx;Ctx.KeyLabel=TEXT("Q");Ctx.bOwnContext=true;Ctx.bPlaying=true;Ctx.bAlive=true;
    Ctx.bClock=true;Ctx.NowMs=5000;Ctx.bMomentumKnown=true;Ctx.MomentumP2=10000;
    Ctx.Card=LDHUD::CardStatsOf(Build.Level,Own.Attributes);
    const LDHUD::FActionView Shown=LDHUD::Action(In,Ctx);
    const LDHUD::FLiveSkillTooltip Plain=LDHUD::EvaluateLiveSkillTooltip(Shown,In,Ctx,&Build,&Own,&Content,false,0,Catalog.Get(),5000);
    TestTrue(TEXT("Without a temporary term the skill's damage carries no tag"),Plain.FinalPrimaryDamageP2>0&&!Plain.bTemporaryDamage
        &&!Plain.Detail.Body.Contains(TEXT("含临时")));
    // +50 法强 (the targeted Q scales with it) from the airdrop's source for 4 more seconds.
    for(FLDCombatAttributeRowView& Row:Own.Attributes)
    {
        if(Row.Attribute==uint8(ELDProjectedAttribute::AP)){Row.Final.Numerator+=50*Row.Final.Denominator;}
    }
    Own.PreviewBonuses={SheetBonus(ELDDemoBonusStat::APFlat,5000,FName(TEXT("airdrop_move_speed")),9000)};
    Ctx.Card=LDHUD::CardStatsOf(Build.Level,Own.Attributes);
    const LDHUD::FLiveSkillTooltip Boosted=LDHUD::EvaluateLiveSkillTooltip(Shown,In,Ctx,&Build,&Own,&Content,false,0,Catalog.Get(),5000);
    TestTrue(TEXT("With it the damage is current and tagged 含临时"),Boosted.bTemporaryDamage&&Boosted.FinalPrimaryDamageP2>Plain.FinalPrimaryDamageP2
        &&Boosted.Detail.Body.Contains(TEXT("（含临时）")));
    TestTrue(TEXT("The next line gives the damage once it ends, on the permanent stats"),Boosted.PermanentPrimaryDamageP2==Plain.FinalPrimaryDamageP2
        &&Boosted.Detail.Body.Contains(FString(LDTerms::Airdrop)+TEXT(" 4 秒后：")+LDHUD::DamageText(Plain.FinalPrimaryDamageP2)));
    return true;
}

// S4 skill formula honesty: the skill popup's numbers are a release's now. The release-time cards (蓄力, 梭哈, 背水, 记账) grow
// the package exactly as the authority does (LDCombatSourceRules::ReleaseGrowth / ApplyReleaseGrowth), the shown damage is
// the damage evaluator's raw hit with that package, and the Alt panel breaks it into base, attribute shares, the card factor
// and each growth. A formula line only ever breaks between terms, so a figure like "(150)" never stands alone.
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FLDHUDSkillBreakdownTest,"Lockdown.Rules.HUDSkillBreakdown",EAutomationTestFlags::EditorContext|EAutomationTestFlags::EngineFilter)
bool FLDHUDSkillBreakdownTest::RunTest(const FString& Parameters)
{
    // The rules fixture registers no display text: row names fall back to the stable ids.
    AddExpectedMessage(TEXT("LD_HUD_DISPLAY_TEXT_MISSING"),ELogVerbosity::Error,EAutomationExpectedMessageFlags::Contains,0,false);
    TSharedPtr<const FLDDemoContentSnapshot> Catalog;
    if(!LDTestApprovedFixture::Read(*this,Catalog)){return false;}
    const FLDDemoContentDefinitions& Content=Catalog->Get();
    // The fallback logs once per id per process: a fresh id makes the expected message occur whatever ran before.
    LDHUD::ContentName(&Content,FGuid::NewGuid().ToString());
    const FName SkillId(TEXT("craft_q_targeted"));
    const FLDDemoAbilityDefinition* Ability=Content.Abilities.FindByPredicate([](const FLDDemoAbilityDefinition& Each){return Each.Id==TEXT("craft_q_targeted");});
    if(!TestNotNull(TEXT("The catalog has the targeted Q"),Ability)){return false;}
    FLDProgressionView Build;Build.bValid=true;Build.Generation=1;Build.Life=1;Build.Level=8;
    FLDActiveSlotView SlotQ;SlotQ.Slot=0;SlotQ.DefinitionId=SkillId;Build.Actives={SlotQ};
    uint16 Serial=1;
    const auto Install=[&Build,&Serial,SkillId](const TCHAR* Card)
    {
        FLDCardInstanceView Each;Each.Serial=Serial++;Each.DefinitionId=Card;Each.Target.Kind=ELDCardTargetKind::Skill;Each.Target.Active=SkillId;
        Build.Cards.Add(Each);
    };
    Install(TEXT("build_heavy"));Install(TEXT("build_heavy"));
    FLDCombatOwnerView Own;Own.Generation=1;Own.Life=1;Own.bHasBody=true;Own.HPP2=200000;Own.MaxHPP2=200000;Own.MomentumP2=5000;Own.MaxMomentumP2=10000;
    const auto Attribute=[](ELDProjectedAttribute Which,int64 Whole)
    {FLDCombatAttributeRowView Row;Row.Attribute=uint8(Which);Row.Final.Numerator=Whole;Row.Final.Denominator=1;return Row;};
    Own.Attributes={Attribute(ELDProjectedAttribute::AD,180),Attribute(ELDProjectedAttribute::AP,140),Attribute(ELDProjectedAttribute::MaxHP,2000)};
    const LDHUD::FCardStats Stats=LDHUD::CardStatsOf(Build.Level,Own.Attributes,&Content.Parameters);
    const auto RowsSum=[](const LDHUD::FDamageBreakdown& Shown)
    {int64 Sum=0;for(const LDHUD::FBreakdownRow& Row:Shown.Rows){Sum+=Row.Kind==LDHUD::EBreakdownKind::Range?0:Row.AmountP2;}return Sum;};
    // Without a conditional multiplier the total is the compiled release's damage, and the rows add up to it.
    const LDHUD::FDamageBreakdown Plain=LDHUD::SkillDamageBreakdown(Content,Build,SkillId,Stats,&Own);
    if(!TestTrue(TEXT("A damaging skill has a breakdown"),Plain.bValid&&Plain.TotalP2>0)){return false;}
    const TArray<FName> Cards=LDHUD::InstalledBuildCards(Build,SkillId,&Content);
    const int64 Compiled=LDHUD::CraftDescription(Content,*Ability,Stats,Cards).Numbers.DamageP2;
    TestEqual(TEXT("Without conditional multipliers the total is the compiled release's damage"),Plain.TotalP2,Compiled);
    TestEqual(TEXT("The rows shown add up to the total shown"),RowsSum(Plain),(Plain.TotalP2+99)/100*100);
    TestTrue(TEXT("The skill row leads and the card term follows"),Plain.Rows.Num()>=2&&Plain.Rows[0].Kind==LDHUD::EBreakdownKind::Skill
        &&Plain.Rows[1].Kind==LDHUD::EBreakdownKind::CardTerm&&Plain.Rows[1].AmountP2>0);
    TestFalse(TEXT("No multiplier row without a multiplier card"),Plain.Rows.ContainsByPredicate([](const LDHUD::FBreakdownRow& Row)
        {return Row.Kind==LDHUD::EBreakdownKind::Multiplier;}));
    // all_in on a full momentum bar and practice's current stacks multiply it; the rows still add up to the total.
    Install(TEXT("build_all_in"));Install(TEXT("card_practice"));
    FLDCombatEntryView Entry;Entry.DefinitionId=SkillId;Entry.FactorKeys={FName(TEXT("card_practice"))};Entry.FactorBps={6600};
    Own.Entries={Entry};
    const LDHUD::FDamageBreakdown Grown=LDHUD::SkillDamageBreakdown(Content,Build,SkillId,Stats,&Own);
    if(!TestTrue(TEXT("The multiplied build has a breakdown"),Grown.bValid)){return false;}
    TestEqual(TEXT("The multiplied rows shown add up to the total shown"),RowsSum(Grown),(Grown.TotalP2+99)/100*100);
    const LDHUD::FBreakdownRow* Practice=Grown.Rows.FindByPredicate([](const LDHUD::FBreakdownRow& Row){return Row.Card==FName(TEXT("card_practice"));});
    TestTrue(TEXT("Practice multiplies at its current stacks"),Practice&&Practice->Kind==LDHUD::EBreakdownKind::Multiplier&&Practice->FactorBp==16600
        &&Practice->AmountP2>0);
    const LDHUD::FBreakdownRow* AllIn=Grown.Rows.FindByPredicate([](const LDHUD::FBreakdownRow& Row){return Row.Card==FName(TEXT("build_all_in"));});
    TestTrue(TEXT("all_in multiplies at a full momentum bar"),AllIn&&AllIn->FactorBp>10000&&AllIn->AmountP2>0);
    return true;
}

// The body row's basic-attack breakdown: the first punch, the third step's extra, the punch cards, rows adding up to the
// total shown, and the sustained rate at the attack speed.
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FLDHUDBasicBreakdownTest,"Lockdown.Rules.HUDBasicBreakdown",EAutomationTestFlags::EditorContext|EAutomationTestFlags::EngineFilter)
bool FLDHUDBasicBreakdownTest::RunTest(const FString& Parameters)
{
    AddExpectedMessage(TEXT("LD_HUD_DISPLAY_TEXT_MISSING"),ELogVerbosity::Error,EAutomationExpectedMessageFlags::Contains,0,false);
    TSharedPtr<const FLDDemoContentSnapshot> Catalog;
    if(!LDTestApprovedFixture::Read(*this,Catalog)){return false;}
    const FLDDemoContentDefinitions& Content=Catalog->Get();
    LDHUD::ContentName(&Content,FGuid::NewGuid().ToString());
    FLDProgressionView Build;Build.bValid=true;Build.Generation=1;Build.Life=1;Build.Level=8;
    uint16 Serial=1;
    const auto Install=[&Build,&Serial](const TCHAR* Card)
    {
        FLDCardInstanceView Each;Each.Serial=Serial++;Each.DefinitionId=Card;Each.Target.Kind=ELDCardTargetKind::Body;
        Build.Cards.Add(Each);
    };
    const auto Attribute=[](ELDProjectedAttribute Which,int64 Numerator,int64 Denominator)
    {FLDCombatAttributeRowView Row;Row.Attribute=uint8(Which);Row.Final.Numerator=Numerator;Row.Final.Denominator=Denominator;return Row;};
    const TArray<FLDCombatAttributeRowView> Attributes={Attribute(ELDProjectedAttribute::AD,180,1),Attribute(ELDProjectedAttribute::AP,140,1),
        Attribute(ELDProjectedAttribute::MaxHP,2000,1),Attribute(ELDProjectedAttribute::AttackSpeed,3,2)};
    const LDHUD::FCardStats Stats=LDHUD::CardStatsOf(Build.Level,Attributes,&Content.Parameters);
    const auto RowsSum=[](const LDHUD::FDamageBreakdown& Shown){int64 Sum=0;for(const LDHUD::FBreakdownRow& Row:Shown.Rows){Sum+=Row.AmountP2;}return Sum;};
    const auto Card=[](const LDHUD::FDamageBreakdown& Shown,const TCHAR* Id)
    {return Shown.Rows.FindByPredicate([Id](const LDHUD::FBreakdownRow& Row){return Row.Card==FName(Id);});};
    const LDHUD::FDamageBreakdown Plain=LDHUD::BasicDamageBreakdown(Content,Build,Stats);
    if(!TestTrue(TEXT("The basic attack has a breakdown"),Plain.bValid&&Plain.Rows.Num()>=1)){return false;}
    const int64 FirstBp=Content.Character.BasicADRatioBp*LDMomentum::ComboRatioBp(Content.Parameters.Combo,1)/10000;
    TestTrue(TEXT("The first punch is AD x the basic ratio x the first step"),Plain.Rows[0].Kind==LDHUD::EBreakdownKind::Skill
        &&Plain.Rows[0].AmountP2==(18000*FirstBp/10000+99)/100*100);
    TestEqual(TEXT("The rows shown add up to the total shown"),RowsSum(Plain),(Plain.TotalP2+99)/100*100);
    TestTrue(TEXT("The sustained rate reads the attack speed"),Plain.PerSecondP2>0&&Plain.PerSecondDetail.Contains(TEXT("1.50")));
    Install(TEXT("build_gouge"));Install(TEXT("build_bleed"));Install(TEXT("card_fuel_the_fire"));Install(TEXT("card_heavy_mallet"));
    const LDHUD::FDamageBreakdown Carded=LDHUD::BasicDamageBreakdown(Content,Build,Stats);
    if(!TestTrue(TEXT("The carded basic attack has a breakdown"),Carded.bValid)){return false;}
    TestEqual(TEXT("The carded rows shown add up to the total shown"),RowsSum(Carded),(Carded.TotalP2+99)/100*100);
    for(const TCHAR* Id:{TEXT("build_gouge"),TEXT("build_bleed"),TEXT("card_fuel_the_fire"),TEXT("card_heavy_mallet")})
    {TestTrue(FString::Printf(TEXT("%s has its own positive row"),Id),Card(Carded,Id)&&Card(Carded,Id)->AmountP2>0);}
    // Phase 2E: 千斤重锤 no longer makes the third punch a certain crit.
    TestFalse(TEXT("千斤重锤 makes no certain crit"),Carded.Rows.ContainsByPredicate([](const LDHUD::FBreakdownRow& Row)
        {return Row.Name==TEXT("暴击")&&Row.Detail.Contains(TEXT("必定"));}));
    TestTrue(TEXT("The body cards add a card term"),Carded.Rows.ContainsByPredicate([](const LDHUD::FBreakdownRow& Row){return Row.Kind==LDHUD::EBreakdownKind::CardTerm;}));
    TestTrue(TEXT("Cards raise both the punch and the rate"),Carded.TotalP2>Plain.TotalP2&&Carded.PerSecondP2>Plain.PerSecondP2);
    // Past the attack-speed cap the conversion reads the uncapped speed (as Combat does); the punch rate stays capped.
    LDHUD::FCardStats Over=Stats;Over.AttackSpeedUncappedP2=100000;
    const LDHUD::FDamageBreakdown Overcap=LDHUD::BasicDamageBreakdown(Content,Build,Over);
    const LDHUD::FBreakdownRow* CappedMallet=Card(Carded,TEXT("card_heavy_mallet"));
    const LDHUD::FBreakdownRow* OverMallet=Card(Overcap,TEXT("card_heavy_mallet"));
    TestTrue(TEXT("千斤重锤 converts the speed above the cap"),CappedMallet&&OverMallet&&OverMallet->AmountP2>CappedMallet->AmountP2);
    TestTrue(TEXT("The rate line still reads the capped speed"),Overcap.PerSecondDetail.Contains(TEXT("1.50")));
    // P1-E: with 先出手 beside it, 千斤重锤's row says its conversion folds (the 折算 badge in its detail).
    TestFalse(TEXT("Alone, the mallet row has no 折算 badge"),OverMallet&&OverMallet->Detail.Contains(TEXT("【折算")));
    Install(TEXT("card_hands_first"));
    const LDHUD::FDamageBreakdown Paired=LDHUD::BasicDamageBreakdown(Content,Build,Over);
    const LDHUD::FBreakdownRow* PairedMallet=Card(Paired,TEXT("card_heavy_mallet"));
    TestTrue(TEXT("Paired, the mallet row wears the 折算 badge"),PairedMallet
        &&PairedMallet->Detail.EndsWith(LDHUD::FoldBadge(Content.Parameters.Cards.MalletHandsShareBp)));
    return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FLDHUDReleaseFormulaTest,"Lockdown.Rules.HUDReleaseFormula",EAutomationTestFlags::EditorContext|EAutomationTestFlags::EngineFilter)
bool FLDHUDReleaseFormulaTest::RunTest(const FString& Parameters)
{
    // Wrapping: one character per unit of width.
    {
        const auto Count=[](const FString& Piece){return float(Piece.Len());};
        const FString Line=TEXT("  伤害 170 = 94 + 50% 攻击力 (150)");
        const TArray<FString> Pieces=LDHUD::WrapFormulaLine(Line,20.f,Count);
        TestTrue(TEXT("A long formula line breaks"),Pieces.Num()>=2);
        bool bWhole=false,bAlone=false,bFits=true;
        for(const FString& Piece:Pieces)
        {
            bWhole|=Piece.Contains(TEXT("50% 攻击力 (150)"));
            bAlone|=Piece.TrimStartAndEnd().StartsWith(TEXT("("));
            bFits&=Piece.Len()<=20;
        }
        TestTrue(TEXT("The attribute term stays whole with its value"),bWhole);
        TestFalse(TEXT("No piece starts with a lone figure"),bAlone);
        TestTrue(TEXT("Every piece fits"),bFits);
        TestTrue(TEXT("A continuation keeps the indent and two more spaces"),Pieces.Num()>=2&&Pieces[1].StartsWith(TEXT("    "))&&!Pieces[1].StartsWith(TEXT("     ")));
        TestTrue(TEXT("A line that fits is untouched"),LDHUD::WrapFormulaLine(TEXT("伤害 50"),20.f,Count)==TArray<FString>({TEXT("伤害 50")}));
        const TArray<FString> Comma=LDHUD::WrapFormulaLine(TEXT("范围 +（生命上限 (5099) × 0.0002），每份最多 +100%"),30.f,Count);
        TestTrue(TEXT("A full-width comma is a break, kept on its line"),Comma.Num()==2&&Comma[0].EndsWith(TEXT("，"))&&Comma[1].Contains(TEXT("每份最多")));
        const TArray<FString> Factor=LDHUD::WrapFormulaLine(TEXT("范围 +（生命上限 (5099) × 0.0002），每份最多 +100%"),16.f,Count);
        TestTrue(TEXT("A term too wide alone breaks only before its own factor"),Factor.ContainsByPredicate([](const FString& Piece){return Piece.TrimStart().StartsWith(TEXT("（生命上限 (5099)"))&&!Piece.Contains(TEXT("0.0002"));}));
        const TArray<FString> Lead=LDHUD::WrapFormulaLine(TEXT("  + 15% 额外生命上限 (2364) → 354.6"),24.f,Count);
        TestTrue(TEXT("A line's leading sign is no break: no empty piece"),Lead.Num()==2&&Lead[0].TrimStart().StartsWith(TEXT("+"))&&!Lead[1].TrimStart().IsEmpty());
        TestEqualSensitive(TEXT("A kind's plain runs take its tag, attributes keep theirs"),LDHUD::FormulaMarkup(TEXT("× 150% 蓄力 · 30% 攻击力 (100)"),TEXT("rel")),
            FString(TEXT("<rel>× 150% 蓄力 · </><ad>30% 攻击力 (100)</>")));
    }
    TSharedPtr<const FLDDemoContentSnapshot> Catalog;
    if(!LDTestApprovedFixture::Read(*this,Catalog)){return false;}
    const FLDDemoContentDefinitions& Content=Catalog->Get();
    LDTestApprovedDisplay::FScopedTable FormulaTable;if(!FormulaTable.RegisterApproved(*this,Content)){return false;}
    const FName SkillId(TEXT("craft_q_targeted"));
    const FLDDemoAbilityDefinition* Ability=Content.Abilities.FindByPredicate([](const FLDDemoAbilityDefinition& Each){return Each.Id==TEXT("craft_q_targeted");});
    if(!TestNotNull(TEXT("The catalog has the targeted Q"),Ability)){return false;}
    // The release-time growth on the compiled terms.
    {
        const TArray<FName> Cards={TEXT("build_all_in"),TEXT("build_desperado"),TEXT("build_charge")};
        const LDHUD::FCraftTerms Plain=LDHUD::CraftTerms(Content,*Ability,5,Cards);
        if(!TestTrue(TEXT("The cards compile on the targeted Q"),Plain.bValid&&Plain.Values.MomentumCostP2>0)){return false;}
        TestEqual(TEXT("Without a release state the package is the compiled one"),Plain.PackageBp,int64(10000));
        TestFalse(TEXT("A skill without 血契 pays momentum"),Plain.bHealthCost);
        const LDHUD::FCraftTerms Pact=LDHUD::CraftTerms(Content,*Ability,5,{FName(TEXT("build_blood_pact"))});
        TestTrue(TEXT("血契 makes the release pay health"),Pact.bValid&&Pact.bHealthCost);
        LDCombatSourceRules::FLDReleaseGrowthInput Release;
        Release.bAllIn=true;Release.bCharge=true;Release.PaidP2=2*Plain.Values.MomentumCostP2;Release.HpP2=30000;Release.MaxHpP2=100000;
        const LDHUD::FCraftTerms Grown=LDHUD::CraftTerms(Content,*Ability,5,Cards,false,nullptr,&Release);
        TestEqual(TEXT("梭哈 paying twice the cost grows x2 (cap x2.5)"),Grown.AllInBp,int64(20000));
        TestEqual(TEXT("蓄力 grows by its ratio"),Grown.ChargeBp,int64(18000));
        TestEqual(TEXT("Seven missing tenths of health grow the amp 7 x 6%"),Grown.AmpBp,int64(14200));
        TestEqual(TEXT("The steps add (x3.22) and hold at x3"),Grown.PackageBp,LDCombatSourceRules::ReleaseGrowthCapBp);
        TestTrue(TEXT("x3.22 is cut to the x3 release cap"),Grown.bPackageClamped);
        Release.bTallyDue=true;
        // The tally is a body card: a due tally doubles whichever skill releases.
        const TArray<FName> WithTally={TEXT("build_all_in"),TEXT("build_desperado"),TEXT("build_charge")};
        const LDHUD::FCraftTerms Capped=LDHUD::CraftTerms(Content,*Ability,5,WithTally,false,nullptr,&Release);
        TestTrue(TEXT("A doubling tally stays at the x3 release cap"),Capped.bValid&&Capped.bPackageClamped&&Capped.PackageBp==LDCombatSourceRules::ReleaseGrowthCapBp);
    }
    // The craft preview reads attack speed on the runtime's scale (attacks per second x 10000, HudFinalOf): an attack-speed
    // damage card adds what its own formula line and the runtime's ScaleStatP2 say, not a hundred times that.
    {
        FLDCombatAttributeRowView Rate;Rate.Attribute=uint8(ELDProjectedAttribute::AttackSpeed);Rate.Final.Numerator=5;Rate.Final.Denominator=4;
        const TArray<FLDCombatAttributeRowView> Rows={Rate};
        LDHUD::FCardStats Fast=LDHUD::CardStatsOf(1,Rows);Fast.DamageFactorBp=10000;
        LDHUD::FCardStats Still=Fast;Still.AttackSpeedP2=0;
        const FName RapidId(TEXT("build_rapid_fire"));
        const FLDDemoCardDefinition* Rapid=LDHUD::CardDefinitionOf(&Content,RapidId);
        const FLDDemoEffectDefinition* Scale=Rapid?Rapid->Effects.FindByPredicate([](const FLDDemoEffectDefinition& E)
            {return E.GetOp()==ELDDemoEffectOp::StatScale&&ELDSkillScaleStat(E.ScaleStat)==ELDSkillScaleStat::AttackSpeed;}):nullptr;
        // Phase 2E: 连珠炮 fires a barrage instead of adding damage by attack speed; only its agility card term reads the rate.
        TestNull(TEXT("build_rapid_fire no longer scales damage with attack speed"),Scale);
        {
            FLDProjectedAttributes Final;Final.AttackSpeed.Numerator=5;Final.AttackSpeed.Denominator=4;
            const TArray<FName> Cards={RapidId};
            const LDHUD::FCraftDescription With=LDHUD::CraftDescription(Content,*Ability,Fast,Cards);
            const LDHUD::FCraftDescription Without=LDHUD::CraftDescription(Content,*Ability,Still,Cards);
            TestTrue(TEXT("build_rapid_fire's craft has damage"),With.Numbers.DamageP2>0);
            // CARDS.SkillScaleAgilityAttackSpeed: the agility card adds its per-card term for the attack speed above the base.
            const int64 CardScaleP2=LDCombatSourceRules::CardStatTermP2(Final,Content.Parameters,ELDMilestoneStat::Agility,false);
            TestTrue(TEXT("The agility card's own scaling term is positive at 1.25 attacks/s"),CardScaleP2>0);
            TestEqual(TEXT("The craft preview adds the card's scaling term on the runtime's scale"),
                With.Numbers.DamageP2-Without.Numbers.DamageP2,CardScaleP2);
        }
    }
    // The popup against the damage evaluator: 蓄力 on the targeted Q with a card damage factor.
    FLDProgressionView Build;Build.bValid=true;Build.Generation=1;Build.Life=1;Build.Level=5;
    FLDActiveSlotView SlotQ;SlotQ.Slot=0;SlotQ.DefinitionId=SkillId;Build.Actives={SlotQ};
    FLDCardInstanceView Charge;Charge.Serial=1;Charge.DefinitionId=TEXT("build_charge");Charge.Target.Kind=ELDCardTargetKind::Skill;Charge.Target.Active=SkillId;
    Build.Cards={Charge};
    FLDCombatOwnerView Own;Own.Generation=1;Own.Life=1;Own.bHasBody=true;Own.HPP2=100000;Own.MaxHPP2=100000;Own.MomentumP2=5000;
    const auto Attribute=[](ELDProjectedAttribute Which,int64 Whole)
    {FLDCombatAttributeRowView Row;Row.Attribute=uint8(Which);Row.Final.Numerator=Whole;Row.Final.Denominator=1;return Row;};
    Own.Attributes={Attribute(ELDProjectedAttribute::AD,137),Attribute(ELDProjectedAttribute::AP,91),Attribute(ELDProjectedAttribute::MaxHP,1000)};
    LDHUD::FActionInput In;In.Slot=LDHUD::EActionSlot::Q;In.bProjected=true;In.bHasSource=true;In.DefinitionId=SkillId;
    In.Name=LDHUD::ContentName(&Content,SkillId.ToString());In.DamageFactorBp=11500;
    In.MomentumCostP2=Ability->Values.MomentumCostP2;In.CooldownMs=Ability->Values.CooldownMs;In.NextCooldownMs=Ability->Values.CooldownMs;
    LDHUD::FActionContext Ctx;Ctx.KeyLabel=TEXT("Q");Ctx.bOwnContext=true;Ctx.bPlaying=true;Ctx.bAlive=true;Ctx.bClock=true;Ctx.NowMs=5000;
    Ctx.bMomentumKnown=true;Ctx.MomentumP2=Own.MomentumP2;Ctx.Card=LDHUD::CardStatsOf(Build.Level,Own.Attributes);
    const LDHUD::FActionView Shown=LDHUD::Action(In,Ctx);
    const LDHUD::FLiveSkillTooltip Tip=LDHUD::EvaluateLiveSkillTooltip(Shown,In,Ctx,&Build,&Own,&Content,true);
    TestEqual(TEXT("The popup's release settles with 蓄力's package"),Tip.ReleasePackageBp,int64(18000));
    LDHUD::FCardStats Stats=LDHUD::CardStatsOf(Build.Level,Own.Attributes);Stats.DamageFactorBp=In.DamageFactorBp;
    // The owner's power reaches the blank through its five-stat term (no stat point here: all of it is unexplained power).
    FLDProjectedAttributes OwnerFinal;OwnerFinal.ADP2=Stats.ADP2;OwnerFinal.APP2=Stats.APP2;OwnerFinal.MaxHPP2=Stats.MaxHPP2;
    // ... and the installed card's own stat point (the popup reads the owner's projected points).
    const LDMilestones::FStatPoints OwnPoints=LDHUD::OwnMilestonePoints(Build,Content);
    const LDHUD::FCraftTerms Terms=LDHUD::CraftTerms(Content,*Ability,Build.Level,{FName(TEXT("build_charge"))},false,&OwnerFinal,nullptr,{},
        &OwnPoints);
    int64 EvaluatedP2=0;
    for(const FLDDemoEffectDefinition& Effect:Terms.Values.Effects)
    {
        if(Effect.GetOp()!=ELDDemoEffectOp::Damage){continue;}
        FLDDamageEvaluationInput Hit;
        Hit.Definition.Emplace(Effect.BaseP2,Effect.ADRatioBp,Effect.APRatioBp,Effect.MaxHPRatioBp);
        Hit.HitClass=ELDCombatHitClass::Ability;Hit.bCritical=false;
        Hit.SourceADP2=Stats.ADP2;Hit.SourceAPP2=Stats.APP2;Hit.SourceMaxHPP2=Stats.BonusMaxHPP2;
        Hit.TargetResistanceP2=0;Hit.TargetHPP2=MAX_int32;Hit.TargetShieldP2=0;Hit.bTargetProtected=false;
        Hit.DamageFactorBp=In.DamageFactorBp;Hit.PackageScaleBp=Tip.ReleasePackageBp;
        const FLDDamageEvaluationResult Result=LDTactical::EvaluateDamage(Hit,*Catalog);
        if(!TestTrue(TEXT("The hit evaluates"),Result.IsSuccess())){return false;}
        EvaluatedP2+=Result.Value->DamageP2;
    }
    TestTrue(TEXT("The targeted Q deals damage"),EvaluatedP2>0);
    TestEqual(TEXT("The popup's damage is the evaluator's hit with the card factor and 蓄力"),Tip.FinalPrimaryDamageP2,EvaluatedP2);
    TestTrue(TEXT("The body shows that damage"),Tip.Detail.Body.Contains(LDHUD::DamageText(EvaluatedP2)+TEXT(" ")+LDTerms::Damage));
    // The Alt panel: the make-up first, each line with its kind.
    if(!TestTrue(TEXT("The panel has lines with a kind each"),!Tip.FormulaLines.IsEmpty()&&Tip.FormulaLines.Num()==Tip.FormulaKinds.Num())){return false;}
    TestTrue(TEXT("Its head is the damage now"),Tip.FormulaKinds[0]==LDHUD::EFormulaKind::Head
        &&Tip.FormulaLines[0].StartsWith(FString(LDTerms::Damage)+TEXT(" ")+LDHUD::DamageText(EvaluatedP2)));
    const auto Has=[&Tip](const FString& Part,LDHUD::EFormulaKind Kind)
    {
        for(int32 Index=0;Index<Tip.FormulaLines.Num();++Index){if(Tip.FormulaKinds[Index]==Kind&&Tip.FormulaLines[Index].Contains(Part)){return true;}}
        return false;
    };
    TestTrue(TEXT("The card damage factor is a card line"),Has(TEXT("× 115% 牌的伤害加成"),LDHUD::EFormulaKind::Card));
    TestTrue(TEXT("蓄力 is a release-time line"),Has(TEXT("× 180% "),LDHUD::EFormulaKind::Release));
    TestTrue(TEXT("The blank's five-stat share is its own line"),Has(TEXT("五维共鸣"),LDHUD::EFormulaKind::Plain));
    TestTrue(TEXT("The installed card follows under its name"),Has(TEXT("「"),LDHUD::EFormulaKind::Head));
    const LDHUD::FLiveSkillTooltip Folded=LDHUD::EvaluateLiveSkillTooltip(Shown,In,Ctx,&Build,&Own,&Content,false);
    TestTrue(TEXT("Folded, the panel is empty and carries no key footer"),Folded.FormulaLines.IsEmpty()&&Folded.FooterHint.IsEmpty()
        &&Folded.FinalPrimaryDamageP2==Tip.FinalPrimaryDamageP2);
    // P1-E: a second copy of one card folds by CARDS.DuplicateCopyShare: the popup's corner chip says so (folded formulas too)
    // and the card's head line wears the amber badge with the copies' total; one copy wears neither.
    {
        TestTrue(TEXT("One copy folds nothing"),Tip.FoldCorner.IsEmpty()&&!Tip.FormulaLines.ContainsByPredicate([](const FString& Line){return Line.Contains(TEXT("【折算"));}));
        FLDProgressionView Twice=Build;
        FLDCardInstanceView Again=Charge;Again.Serial=2;Twice.Cards.Add(Again);
        const LDHUD::FLiveSkillTooltip Doubled=LDHUD::EvaluateLiveSkillTooltip(Shown,In,Ctx,&Twice,&Own,&Content,true);
        const LDHUD::FLiveSkillTooltip DoubledShut=LDHUD::EvaluateLiveSkillTooltip(Shown,In,Ctx,&Twice,&Own,&Content,false);
        TestEqual(TEXT("A second copy puts the 折算 chip in the popup's corner"),Doubled.FoldCorner,FString(TEXT("折算 ×65%")));
        TestEqual(TEXT("The chip shows without the formulas too"),DoubledShut.FoldCorner,Doubled.FoldCorner);
        const FString Badge=LDHUD::CopyFoldBadge(2,0,Content.Parameters.Cards.DuplicateCopyShareBp);
        const int32 HeadAt=Doubled.FormulaLines.IndexOfByPredicate([&Badge](const FString& Line){return Line.Contains(TEXT("」×2"))&&Line.EndsWith(Badge);});
        TestTrue(TEXT("The doubled card's head line wears the badge with the copies' total"),!Badge.IsEmpty()&&HeadAt!=INDEX_NONE
            &&Doubled.FormulaKinds[HeadAt]==LDHUD::EFormulaKind::Head);
        if(HeadAt!=INDEX_NONE)
        {
            TestTrue(TEXT("Marked up, the badge takes the amber fold style inside the head line"),
                LDHUD::FormulaMarkup(Doubled.FormulaLines[HeadAt],TEXT("head")).EndsWith(TEXT("<fold>")+Badge+TEXT("</>")));
        }
    }
    return true;
}

// Phase 4 A3: the Alt formula dock breaks every line inside its width. A CJK sentence with few term breaks (吨位碾压's
// "你的血量百分比高于目标时：…") takes a soft break after its colon or between two CJK characters, never inside an
// attribute run; then every card's formula line of the approved content fits the dock at 1080p, measured with a
// conservative glyph estimate (CJK and full-width 1 em, other characters 0.6 em, a space 0.3 em at LDHUDStyle::TypeTiny).
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FLDHUDFormulaDockFitTest,"Lockdown.Rules.HUDFormulaDockFit",EAutomationTestFlags::EditorContext|EAutomationTestFlags::EngineFilter)
bool FLDHUDFormulaDockFitTest::RunTest(const FString& Parameters)
{
    const auto Count=[](const FString& Piece){return float(Piece.Len());};
    {
        const TArray<FString> Cjk=LDHUD::WrapFormulaLine(TEXT("  你的血量百分比高于目标时：额外击退 1.5 米，并减速 30% · 2 秒"),16.f,Count);
        bool bFits=true;
        for(const FString& Piece:Cjk){bFits&=Piece.Len()<=16;}
        TestTrue(FString::Printf(TEXT("A CJK sentence without term breaks still fits: %s"),*FString::Join(Cjk,TEXT(" | "))),bFits&&Cjk.Num()>=3);
        TestTrue(TEXT("The soft breaks keep the whole text in order"),FString::Join(Cjk,TEXT("")).Replace(TEXT(" "),TEXT(""))
            ==FString(TEXT("你的血量百分比高于目标时：额外击退1.5米，并减速30%·2秒")));
        TestFalse(TEXT("No piece starts with closing punctuation"),Cjk.ContainsByPredicate([](const FString& Piece)
            {const FString Lead=Piece.TrimStart();return Lead.StartsWith(TEXT("："))||Lead.StartsWith(TEXT("，"))||Lead.StartsWith(TEXT("%"));}));
        const TArray<FString> Colon=LDHUD::WrapFormulaLine(TEXT("额外结算：目标身上每层灼烧追加一次伤害"),12.f,Count);
        TestTrue(FString::Printf(TEXT("A full-width colon is the preferred soft break: %s"),*FString::Join(Colon,TEXT(" | "))),
            Colon.Num()>=2&&Colon[0]==TEXT("额外结算："));
        const TArray<FString> Term=LDHUD::WrapFormulaLine(TEXT("每层追加额外生命上限 (2364)"),8.f,Count);
        TestTrue(TEXT("A soft break never cuts an attribute run"),Term.ContainsByPredicate([](const FString& Piece){return Piece.Contains(TEXT("额外生命上限 (2364)"));}));
    }
    TSharedPtr<const FLDDemoContentSnapshot> Catalog;
    if(!LDTestApprovedFixture::Read(*this,Catalog)){return false;}
    const FLDDemoContentDefinitions& Content=Catalog->Get();
    LDTestApprovedDisplay::FScopedTable FormulaTable;if(!FormulaTable.RegisterApproved(*this,Content)){return false;}
    const float Em=float(LDHUDStyle::TypeTiny)*4.f/3.f;
    const auto Glyphs=[Em](const FString& Piece)
    {
        float Width=0.f;
        for(const TCHAR Each:Piece){Width+=Each==TEXT(' ')?.3f:Each<0x2000?.6f:1.f;}
        return Width*Em;
    };
    const float DockW=LDHUDStyle::DetailPopupW-LDHUDStyle::FormulaDockInset;
    LDHUD::FCardStats L1;L1.Level=1;L1.ADP2=10000;L1.APP2=10000;L1.MaxHPP2=100000;L1.BonusMaxHPP2=0;L1.ResistP2=0;
    LDHUD::FCardStats L16=L1;L16.Level=16;L16.ADP2=40000;L16.APP2=40000;L16.MaxHPP2=400000;L16.BonusMaxHPP2=150000;L16.ResistP2=6000;
    int32 Lines=0;
    bool bHpLead=false;
    for(const FLDDemoCardDefinition& Card:Content.Cards)
    {
        bHpLead|=Card.Effects.ContainsByPredicate([](const FLDDemoEffectDefinition& Effect){return Effect.GetOp()==ELDDemoEffectOp::HpLead;});
        for(const LDHUD::FCardStats& Stats:{L1,L16})
        {
            const LDHUD::FCardFormula Numbers=HudFullFormula(&Content,FName(*Card.Id),Stats,1);
            TArray<FString> Dock;
            for(const FString& Row:Numbers.Lines){Dock.Add(TEXT("  ")+Row);}
            for(const FString& Row:Numbers.FlatCosts){Dock.Add(TEXT("  代价：")+Row);}
            for(const FString& Row:Numbers.Costs){Dock.Add(TEXT("  代价：")+Row);}
            for(const FString& Row:Dock)
            {
                ++Lines;
                for(const FString& Piece:LDHUD::WrapFormulaLine(Row,DockW,Glyphs))
                {
                    if(Glyphs(Piece)>DockW)
                    {AddError(FString::Printf(TEXT("%s: a formula piece runs past the %.0f px dock (%.0f px): %s"),*Card.Id,DockW,Glyphs(Piece),*Piece));}
                }
            }
        }
    }
    TestTrue(TEXT("The approved content has formula lines and the 吨位碾压 lead card"),Lines>0&&bHpLead);
    return true;
}

// P1-E 折算角标: the badge text, its one amber run inside a formula line, and the copies' total (a recipe's own copies whole).
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FLDHUDFoldBadgeTest,"Lockdown.Rules.HUDFoldBadge",EAutomationTestFlags::EditorContext|EAutomationTestFlags::EngineFilter)
bool FLDHUDFoldBadgeTest::RunTest(const FString& Parameters)
{
    TestEqual(TEXT("The share alone"),LDHUD::FoldBadge(2500),FString(TEXT("【折算 ×25%】")));
    TestEqual(TEXT("The share and the value it folds to"),LDHUD::FoldBadge(2500,TEXT("2.5%")),FString(TEXT("【折算 ×25% → 2.5%】")));
    TestEqual(TEXT("Two copies: the second adds 65%"),LDHUD::CopyFoldBadge(2,0,6500),FString(TEXT("【折算 ×65% → 合计 ×1.65】")));
    TestEqual(TEXT("Three copies: two fold"),LDHUD::CopyFoldBadge(3,0,6500),FString(TEXT("【折算 ×65% → 合计 ×2.3】")));
    TestTrue(TEXT("One copy, or the copies a recipe asks for, fold nothing"),LDHUD::CopyFoldBadge(1,0,6500).IsEmpty()
        &&LDHUD::CopyFoldBadge(2,2,6500).IsEmpty());
    TestEqual(TEXT("Past the recipe's copies the rest fold"),LDHUD::CopyFoldBadge(3,2,6500),FString(TEXT("【折算 ×65% → 合计 ×2.65】")));
    const FString Line=TEXT("当前和「千斤重锤」同装：【折算 ×25% → 2.5%】。单装时：10%。");
    const TArray<LDHUD::FCardRun> Runs=LDHUD::FormulaRuns(Line);
    const LDHUD::FCardRun* Fold=Runs.FindByPredicate([](const LDHUD::FCardRun& Run){return Run.Ink==LDHUD::ECardInk::Fold;});
    TestTrue(TEXT("The badge is one amber term run, value included"),Fold&&Fold->bTerm&&Fold->Text==TEXT("【折算 ×25% → 2.5%】")
        &&Runs.FilterByPredicate([](const LDHUD::FCardRun& Run){return Run.Ink==LDHUD::ECardInk::Fold;}).Num()==1);
    FString Joined;
    for(const LDHUD::FCardRun& Run:Runs){Joined+=Run.Text;}
    TestEqual(TEXT("The runs keep the whole line"),Joined,Line);
    TestEqualSensitive(TEXT("Marked up, the badge takes the fold style and the rest its kind's"),
        LDHUD::FormulaMarkup(TEXT("叠加 ×2 · 【折算 ×65% → 合计 ×1.65】"),TEXT("card")),
        FString(TEXT("<card>叠加 ×2 · </><fold>【折算 ×65% → 合计 ×1.65】</>")));
    TestTrue(TEXT("An unclosed bracket stays plain text"),!LDHUD::FormulaRuns(TEXT("【折算 ×25%")).ContainsByPredicate(
        [](const LDHUD::FCardRun& Run){return Run.Ink==LDHUD::ECardInk::Fold;}));
    // The wrap never breaks inside the badge.
    const auto Count=[](const FString& Piece){return float(Piece.Len());};
    bool bWhole=false;
    for(const FString& Piece:LDHUD::WrapFormulaLine(TEXT("  第三拳伤害 +1% · 已和先出手同装【折算 ×25% → 每 1% +0.5%】 · 最多 +60%"),24.f,Count))
    {bWhole|=Piece.Contains(TEXT("【折算 ×25% → 每 1% +0.5%】"));}
    TestTrue(TEXT("A wrapped line keeps the badge whole"),bWhole);
    // The build page's pre-pick row: a further copy's changes open with the badge, which the row draws at its end in the fold
    // amber (FCraftSlotPreview::Fold); a card that adds whole, or a slot that refuses it, shows none.
    {
        const FString Badge=LDHUD::FoldBadge(6500);
        LDHUD::FCraftSlotPreview Folded;
        Folded.Key=TEXT("Q");
        Folded.Fit=LDHUD::ECraftFit::Fits;
        Folded.Changes={Badge,TEXT("伤害 45 → 75")};
        TestEqual(TEXT("The pre-pick row's end shows the copy's 折算 badge"),Folded.Fold(),Badge);
        TestTrue(TEXT("Its line still opens its changes with the badge"),Folded.Line().Contains(Badge+TEXT(" · 伤害 +30")));
        const TArray<LDHUD::FCardRun> RowRuns=LDHUD::FormulaRuns(Folded.Fold());
        TestTrue(TEXT("The row's badge is one fold-amber run"),RowRuns.ContainsByPredicate([&Badge](const LDHUD::FCardRun& Run)
            {return Run.Ink==LDHUD::ECardInk::Fold&&Run.Text==Badge;}));
        LDHUD::FCraftSlotPreview Whole=Folded;
        Whole.Changes={TEXT("伤害 45 → 75")};
        LDHUD::FCraftSlotPreview Refused=Folded;
        Refused.Fit=LDHUD::ECraftFit::Refused;
        TestTrue(TEXT("A whole copy or a refusing slot draws no badge"),Whole.Fold().IsEmpty()&&Refused.Fold().IsEmpty());
    }
    return true;
}

// A match that ends with the own shield up and the scoreboard pinned open (Results, then the Lobby): leaving play snaps the board
// and its full-screen blur shade away, unpins it, hides the status row over the band with the band's other siblings and empties
// every list they paint from, so neither a blur nor a lit shield icon stays over the room.
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FLDHUDLeaveCombatPresentationTest,"Lockdown.Rules.HUDLeaveCombatPresentation",EAutomationTestFlags::EditorContext|EAutomationTestFlags::EngineFilter)
bool FLDHUDLeaveCombatPresentationTest::RunTest(const FString& Parameters)
{
    auto* HUD=NewObject<ULDHUD>();
    HUD->ScorePanel=NewObject<UBorder>(HUD);HUD->ScoreShade=NewObject<UBorder>(HUD);
    HUD->BarStatusSpot=NewObject<USizeBox>(HUD);HUD->LifeText=NewObject<UTextBlock>(HUD);
    for(UWidget* Shown:{static_cast<UWidget*>(HUD->ScorePanel.Get()),static_cast<UWidget*>(HUD->ScoreShade.Get()),
        static_cast<UWidget*>(HUD->BarStatusSpot.Get()),static_cast<UWidget*>(HUD->LifeText.Get())})
    {Shown->SetVisibility(ESlateVisibility::HitTestInvisible);}
    HUD->bBoardPinned=true;HUD->bScoreboardSounded=true;HUD->ScoreHold=LDHUD::EScoreboardHold::Board;
    LDHUD::FSelfIconView Shield;Shield.Key=TEXT("shield");Shield.Glyph=TEXT("盾");Shield.bPositive=true;
    HUD->BarStatusItems.Add(Shield);HUD->BarStatusRows.Add({0});HUD->BarStatusLeft.Add(.5f);HUD->BarStatusSecs.Add(TEXT("1"));
    HUD->BarStatusTextures.Add(nullptr);HUD->BarStatusHits.Add({FSlateRect(0,0,10,10),0});
    HUD->OwnStatusMarks.AddDefaulted();HUD->OwnStatusHitRects.Add(FSlateRect(0,0,10,10));
    HUD->LeaveCombatPresentation();
    TestTrue(TEXT("The scoreboard and its blur shade are gone"),
        HUD->ScorePanel->GetVisibility()==ESlateVisibility::Collapsed&&HUD->ScoreShade->GetVisibility()==ESlateVisibility::Collapsed);
    TestTrue(TEXT("The board is unpinned and released"),!HUD->bBoardPinned&&!HUD->bScoreboardSounded&&HUD->ScoreHold==LDHUD::EScoreboardHold::None);
    TestTrue(TEXT("The status row and the life line over the band hide"),
        HUD->BarStatusSpot->GetVisibility()==ESlateVisibility::Collapsed&&HUD->LifeText->GetVisibility()==ESlateVisibility::Collapsed);
    TestTrue(TEXT("No status icon is left to paint"),HUD->BarStatusItems.IsEmpty()&&HUD->BarStatusRows.IsEmpty()&&HUD->BarStatusHits.IsEmpty()
        &&HUD->BarStatusMotion.IsEmpty()&&HUD->OwnStatusMarks.IsEmpty()&&HUD->OwnStatusHitRects.IsEmpty());
    return true;
}

// The bouncing flight's legs the aim preview draws are the authority's (LDFlightPath): the wall stop found by the same bisection,
// a wall bounce mirrored on its normal (straight back without one), and a board's turn mirrored about its face, straight back
// when met end on (|cos| under COMBAT.BoardEdgeOnRatio).
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FLDFlightPathPreviewTest,"Lockdown.Rules.HUDFlightPathPreview",EAutomationTestFlags::EditorContext|EAutomationTestFlags::EngineFilter)
bool FLDFlightPathPreviewTest::RunTest(const FString& Parameters)
{
    using LDFlightPath::ESight;
    const FVector From(0.,0.,0.),To(800.,0.,0.);
    // A wall standing 300 cm out: the clear prefix ends just short of it, within one bisection step.
    double Fraction=-1.;
    const bool bFound=LDFlightPath::Bisect([](const FVector&,const FVector& B){return B.X<300.?ESight::Clear:ESight::Stopped;},From,To,Fraction);
    TestTrue(TEXT("The bisection finds the wall"),bFound);
    // Every clear probe lies before the wall, and the last halving leaves one step (800 cm / 2^Bisections) to it at most.
    TestTrue(TEXT("It stops just short of the wall"),Fraction*800.<300.&&Fraction*800.>=300.-800./double(1<<LDFlightPath::Bisections));
    TestFalse(TEXT("A faulting sight finds no stop"),LDFlightPath::Bisect([](const FVector&,const FVector&){return ESight::Fault;},From,To,Fraction));
    // A wall bounce: 45 degrees in, 45 degrees out; no wall normal sends it straight back.
    const FVector In=FVector(1.,1.,0.).GetSafeNormal();
    TestTrue(TEXT("A wall mirrors the flight"),LDFlightPath::WallBounce(In,FVector(-1.,0.,0.)).Equals(FVector(-1.,1.,0.).GetSafeNormal(),1e-6));
    TestTrue(TEXT("No normal turns it straight back"),LDFlightPath::WallBounce(In,FVector::ZeroVector).Equals(-In,1e-6));
    // A board: mirrored about its face, straight back end on.
    TestTrue(TEXT("A board mirrors the flight about its face"),LDFlightPath::BoardTurn(In,FVector(-1.,0.,0.),.2).Equals(FVector(-1.,1.,0.).GetSafeNormal(),1e-6));
    const FVector Grazing=FVector(.1,1.,0.).GetSafeNormal();
    TestTrue(TEXT("A board met end on sends it straight back"),LDFlightPath::BoardTurn(Grazing,FVector(-1.,0.,0.),.2).Equals(-Grazing,1e-6));
    TestTrue(TEXT("A board without a face sends it straight back"),LDFlightPath::BoardTurn(In,FVector::ZeroVector,.2).Equals(-In,1e-6));
    return true;
}
