#include "Battle/JRPGBattleUISubsystem.h"
#include "Arts/ArtsSubsystem.h"
#include "Arts/JRPGArtSequence.h"
#include "Battle/BattleSubsystem.h"
#include "Battle/EnemyData.h"
#include "Battle/JRPGBattleSceneSubsystem.h"
#include "Battle/JRPGEncounterTypes.h"
#include "Core/CoreSubsystem.h"
#include "Engine/DataTable.h"
#include "Engine/GameInstance.h"
#include "Engine/World.h"
#include "Party/CharacterData.h"
#include "TimerManager.h"
#include "UI/WebUISubsystem.h"
#include "UI/WebUIScripting.h"
#include "GameFramework/PlayerController.h"
#include "Engine/GameViewportClient.h"
#include "Engine/Engine.h"
#include "Battle/JRPGBattlePawn.h"
#include "Battle/JRPGBattleArena.h"

namespace
{
	FString HeroDisplayName(FName Key)
	{
		const UDataTable* Characters = UCoreSubsystem::ResolveDataTable(TEXT("DT_Characters"));
		const FCharacterData* Row = Characters ? Characters->FindRow<FCharacterData>(Key, TEXT("BattleUI"), false) : nullptr;
		return Row && !Row->DisplayName.IsEmpty() ? Row->DisplayName.ToString() : Key.ToString();
	}

	/** O nome de cada inimigo, por slot, com o sufixo A / B ("Frog A"); vale a luta toda, então conta os vivos e os caídos. */
	TMap<int32, FString> EnemyLabels(const TArray<FJRPGCombatant>& Combatants)
	{
		TArray<int32> Slots;
		TArray<FName> Keys;
		TArray<FString> Names;
		for (const FJRPGCombatant& C : Combatants)
		{
			if (C.Side == EJRPGBattleSide::Enemy)
			{
				FJRPGEnemyData Row;
				const bool bFound = UJRPGEncounterLibrary::GetEnemyData(C.Key, Row);
				Slots.Add(C.SlotIndex);
				Keys.Add(C.Key);
				Names.Add(bFound && !Row.DisplayName.IsEmpty() ? Row.DisplayName.ToString() : C.Key.ToString());
			}
		}
		const TArray<FString> Labels = JRPGBattleMenu::MakeEnemyLabels(Keys, Names);
		TMap<int32, FString> Out;
		for (int32 i = 0; i < Slots.Num(); ++i)
		{
			Out.Add(Slots[i], Labels[i]);
		}
		return Out;
	}

	/** O que a tela mostra de um inimigo além do HP: "el:'fire',lv:2,boss:false,capture:true". */
	FString EnemyTraitsJS(FName Key)
	{
		FJRPGEnemyData Row;
		UJRPGEncounterLibrary::GetEnemyData(Key, Row);
		// O level do monstro é o fim da key ("gimard_lv2"); sem ele, 1
		FString Base;
		FString Level;
		const bool bHasLevel = Key.ToString().Split(TEXT("_lv"), &Base, &Level, ESearchCase::IgnoreCase, ESearchDir::FromEnd) && Level.IsNumeric();
		// Evil não tem ícone (e nenhuma row usa)
		const bool bIcon = Row.Element != EJRPGElement::None && Row.Element != EJRPGElement::Evil;
		const FString Element = bIcon ? StaticEnum<EJRPGElement>()->GetNameStringByValue(static_cast<int64>(Row.Element)).ToLower() : FString();
		return FString::Printf(TEXT("el:%s,lv:%d,boss:%s,capture:%s"), *JRPGWebUI::ToJSStringLiteral(Element), bHasLevel ? FCString::Atoi(*Level) : 1,
			Row.bIsBoss ? TEXT("true") : TEXT("false"), !Row.CaptureSeru.IsNone() && Row.CatchRate > 0 ? TEXT("true") : TEXT("false"));
	}
}

bool UJRPGBattleUISubsystem::DoesSupportWorldType(const EWorldType::Type WorldType) const
{
	return WorldType == EWorldType::Game || WorldType == EWorldType::PIE;
}

void UJRPGBattleUISubsystem::Initialize(FSubsystemCollectionBase& Collection)
{
	// A cena é quem diz quando a luta está de pé (OnSceneAssembled): tem que existir antes
	Collection.InitializeDependency<UJRPGBattleSceneSubsystem>();
	Super::Initialize(Collection);
}

UBattleSubsystem* UJRPGBattleUISubsystem::GetBattle() const
{
	const UWorld* World = GetWorld();
	const UGameInstance* GI = World ? World->GetGameInstance() : nullptr;
	return GI ? GI->GetSubsystem<UBattleSubsystem>() : nullptr;
}

UWebUISubsystem* UJRPGBattleUISubsystem::GetWebUI() const
{
	const UWorld* World = GetWorld();
	const UGameInstance* GI = World ? World->GetGameInstance() : nullptr;
	return GI ? GI->GetSubsystem<UWebUISubsystem>() : nullptr;
}

void UJRPGBattleUISubsystem::OnWorldBeginPlay(UWorld& InWorld)
{
	Super::OnWorldBeginPlay(InWorld);

	if (UBattleSubsystem* Battle = GetBattle())
	{
		Battle->OnBattleStarted.AddDynamic(this, &UJRPGBattleUISubsystem::HandleBattleStarted);
		Battle->OnBattleEnded.AddDynamic(this, &UJRPGBattleUISubsystem::HandleBattleEnded);
		Battle->OnBattleEvent.AddDynamic(this, &UJRPGBattleUISubsystem::HandleBattleEvent);
		Battle->OnSlotChanged.AddDynamic(this, &UJRPGBattleUISubsystem::HandleSlotChanged);
		Battle->OnCommandRefused.AddDynamic(this, &UJRPGBattleUISubsystem::HandleCommandRefused);
	}
	if (UJRPGBattleSceneSubsystem* Scene = InWorld.GetSubsystem<UJRPGBattleSceneSubsystem>())
	{
		Scene->OnSceneAssembled.AddDynamic(this, &UJRPGBattleUISubsystem::HandleSceneAssembled);
		Scene->OnFieldShown.AddDynamic(this, &UJRPGBattleUISubsystem::HandleFieldShown);
		Scene->OnIntroStageChanged.AddDynamic(this, &UJRPGBattleUISubsystem::HandleIntroStage);
	}
	PostActorTickHandle = FWorldDelegates::OnWorldPostActorTick.AddUObject(this, &UJRPGBattleUISubsystem::HandlePostActorTick);
	if (UWebUISubsystem* WebUI = GetWebUI())
	{
		WebUI->OnBattleUIInput.AddUObject(this, &UJRPGBattleUISubsystem::HandleUIInput);
	}
}

void UJRPGBattleUISubsystem::Deinitialize()
{
	FWorldDelegates::OnWorldPostActorTick.Remove(PostActorTickHandle);
	SetArtCaption(TEXT("null"));
	if (UWorld* World = GetWorld())
	{
		World->GetTimerManager().ClearTimer(AutoTimer);
		if (UBattleSubsystem* Battle = GetBattle())
		{
			Battle->OnBattleStarted.RemoveDynamic(this, &UJRPGBattleUISubsystem::HandleBattleStarted);
			Battle->OnBattleEnded.RemoveDynamic(this, &UJRPGBattleUISubsystem::HandleBattleEnded);
			Battle->OnBattleEvent.RemoveDynamic(this, &UJRPGBattleUISubsystem::HandleBattleEvent);
			Battle->OnSlotChanged.RemoveDynamic(this, &UJRPGBattleUISubsystem::HandleSlotChanged);
			Battle->OnCommandRefused.RemoveDynamic(this, &UJRPGBattleUISubsystem::HandleCommandRefused);
		}
		if (UJRPGBattleSceneSubsystem* Scene = World->GetSubsystem<UJRPGBattleSceneSubsystem>())
		{
			Scene->OnSceneAssembled.RemoveDynamic(this, &UJRPGBattleUISubsystem::HandleSceneAssembled);
			Scene->OnFieldShown.RemoveDynamic(this, &UJRPGBattleUISubsystem::HandleFieldShown);
			Scene->OnIntroStageChanged.RemoveDynamic(this, &UJRPGBattleUISubsystem::HandleIntroStage);
			Scene->SetDebugPromptSuppressed(false);
		}
		if (UWebUISubsystem* WebUI = GetWebUI())
		{
			WebUI->OnBattleUIInput.RemoveAll(this);
			HideIntroBanner();
			HideCombatHUD();
			ClearHitNumbers();
			// O mapa saiu com o menu na tela: devolve o input ao jogo
			if (bMenuUp)
			{
				WebUI->CloseBattleUI();
			}
		}
	}
	bMenuUp = false;
	bFightOn = false;
	bSceneUp = false;
	Super::Deinitialize();
}

// ---------------------------------------------------------------------------------------------
// A luta e a cena
// ---------------------------------------------------------------------------------------------

void UJRPGBattleUISubsystem::HandleBattleStarted(const FJRPGBattleSetup& Setup, const TArray<FJRPGCombatant>& Combatants)
{
	// Uma luta nova: táticas e auto zerados; a UI espera a cena de pé
	HideMenu();
	HideCombatHUD();
	Menu.ResetFight();
	bFightOn = true;
	LastRefusal.Reset();
	// Com a transição em 0 a cena monta dentro do próprio OnBattleStarted, às vezes antes deste handler: confere
	const UJRPGBattleSceneSubsystem* Scene = GetWorld() ? GetWorld()->GetSubsystem<UJRPGBattleSceneSubsystem>() : nullptr;
	bSceneUp = Scene && Scene->IsFieldHidden() && Scene->GetArena() != nullptr;
	TryShowMenu();
}

void UJRPGBattleUISubsystem::HandleBattleEnded(EJRPGBattleResult Result)
{
	bFightOn = false;
	bSceneUp = false;
	HideIntroBanner();
	ClearHitNumbers();
	HideMenu();
	Menu.ResetFight();
}

void UJRPGBattleUISubsystem::HandleFieldShown()
{
	bSceneUp = false;
	HideIntroBanner();
	HideCombatHUD();
}

// ---------------------------------------------------------------------------------------------
// Os golpes na tela
// ---------------------------------------------------------------------------------------------

void UJRPGBattleUISubsystem::HandleBattleEvent(const FJRPGBattleEvent& Event)
{
	const UBattleSubsystem* Battle = GetBattle();
	UWebUISubsystem* WebUI = GetWebUI();
	if (!bUIEnabled || !Battle || !WebUI)
	{
		return;
	}
	const TArray<FJRPGCombatant>& Combatants = Battle->GetCombatants();
	const FJRPGCombatant* Target = Combatants.IsValidIndex(Event.TargetSlot) ? &Combatants[Event.TargetSlot] : nullptr;
	const bool bTargetIsEnemy = Target && Target->Side == EJRPGBattleSide::Enemy;

	auto ShowHeroHP = [this, WebUI, Target](int32 From)
	{
		bCombatHUDUp = true;
		if (VictimSlot != Target->SlotIndex)
		{
			VictimSlot = Target->SlotIndex;
			VictimStartAP = Target->AP;
		}
		WebUI->CallBattleHUD(FString::Printf(TEXT("hp({slot:%d,name:%s,hp:%d,maxhp:%d,from:%d,mp:%d,maxmp:%d,ap:%d,maxap:%d,gained:%d})"),
			Target->SlotIndex, *JRPGWebUI::ToJSStringLiteral(HeroDisplayName(Target->Key)), Target->HP, Target->MaxHP, From, Target->MP,
			Target->MaxMP, Target->AP, FMath::Max(Target->MaxAP, 1), FMath::Max(Target->AP - VictimStartAP, 0)));
	};
	auto ShowFoe = [this, WebUI, &Combatants](const FJRPGCombatant& Foe)
	{
		bCombatHUDUp = true;
		WebUI->CallBattleHUD(FString::Printf(TEXT("foe({slot:%d,name:%s,hp:%d,maxhp:%d,%s})"), Foe.SlotIndex,
			*JRPGWebUI::ToJSStringLiteral(EnemyLabels(Combatants).FindRef(Foe.SlotIndex)), Foe.HP, Foe.MaxHP, *EnemyTraitsJS(Foe.Key)));
	};

	switch (Event.Type)
	{
	case EJRPGBattleEventType::RoundStart:
		// O menu de comandos vai abrir por cima
		HideCombatHUD();
		break;
	case EJRPGBattleEventType::ActionStart:
		// O resumo e o HP da ação anterior ficam até aqui (a reação do alvo e a pausa entre as ações)
		HideCombatHUD();
		ActionHits = 0;
		ActionDamage = 0;
		ActionSlot = Event.SlotIndex;
		ActionLearnedArts.Reset();
		VictimSlot = INDEX_NONE;
		// A barra do boss fica a execução inteira, também na vez dele e na dos outros
		for (const FJRPGCombatant& C : Combatants)
		{
			FJRPGEnemyData Row;
			if (C.Side == EJRPGBattleSide::Enemy && C.bAlive && UJRPGEncounterLibrary::GetEnemyData(C.Key, Row) && Row.bIsBoss)
			{
				ShowFoe(C);
			}
		}
		if (bTargetIsEnemy && Combatants.IsValidIndex(Event.SlotIndex) && Combatants[Event.SlotIndex].Side == EJRPGBattleSide::Party)
		{
			ShowFoe(*Target);
		}
		// O HP de quem vai apanhar já entra na tela antes do primeiro golpe
		if (Target && !bTargetIsEnemy && Combatants.IsValidIndex(Event.SlotIndex) && Combatants[Event.SlotIndex].Side == EJRPGBattleSide::Enemy)
		{
			ShowHeroHP(Target->HP);
		}
		break;
	case EJRPGBattleEventType::ArtLearned:
		ActionLearnedArts.Add(Event.ArtKey);
		break;
	case EJRPGBattleEventType::Damage:
		if (!Target)
		{
			break;
		}
		// O anel do original tem 8 lugares: o nono golpe toma o do mais velho
		if (HitNumbers.Num() >= 8)
		{
			HitNumbers.RemoveAt(0);
		}
		HitNumbers.Add({ NextHitNumberId++, Event.TargetSlot, Event.Value, Event.Frame });
		// Sem HitIndex o dano é de uma condição (veneno): mostra o número, mas não é um golpe da ação
		if (Event.HitIndex >= 0)
		{
			++ActionHits;
			ActionDamage += Event.Value;
		}
		if (!bTargetIsEnemy)
		{
			ShowHeroHP(FMath::Min(Target->HP + Event.Value, Target->MaxHP));
		}
		else
		{
			ShowFoe(*Target);
		}
		break;
	case EJRPGBattleEventType::APChanged:
		// O AP de quem apanha sobe logo depois do golpe (o de quem age é o das Arts dele: não abre o card)
		if (Target && Event.TargetSlot == VictimSlot && Event.TargetSlot != ActionSlot)
		{
			ShowHeroHP(Target->HP);
		}
		break;
	case EJRPGBattleEventType::ActionEnd:
		if (ActionHits > 0)
		{
			bCombatHUDUp = true;
			WebUI->CallBattleHUD(FString::Printf(TEXT("summary({hits:%d,damage:%d})"), ActionHits, ActionDamage));
		}
		break;
	default:
		break;
	}
}

void UJRPGBattleUISubsystem::HandlePostActorTick(UWorld* World, ELevelTick TickType, float DeltaSeconds)
{
	if (World == GetWorld())
	{
		UpdateHitNumbers();
		UpdateArtCaption();
	}
}

void UJRPGBattleUISubsystem::UpdateArtCaption()
{
	const UJRPGBattleSceneSubsystem* Scene = GetWorld()->GetSubsystem<UJRPGBattleSceneSubsystem>();
	const AJRPGBattleArena* Arena = Scene ? Scene->GetArena() : nullptr;
	const AJRPGBattlePawn* Actor = Arena && bUIEnabled ? Arena->GetPawnForSlot(ActionSlot) : nullptr;
	FJRPGActionStep Step;
	float ClipSeconds = 0.0f;
	float ClipLength = 0.0f;
	const FJRPGArtData* Art = Actor && Actor->GetPlayingStep(Step, ClipSeconds, ClipLength)
		&& (Step.Kind == EJRPGActionStepKind::SpecialStarter || Step.Kind == EJRPGActionStepKind::Art)
		? UJRPGArtSequenceLibrary::FindArt(Step.ArtKey) : nullptr;
	if (!Art)
	{
		SetArtCaption(TEXT("null"));
		return;
	}
	if (Step.Kind == EJRPGActionStepKind::SpecialStarter)
	{
		// A ordem do original: a marca da Super e a da Miracle, depois a Art nova, e a Hyper é o que sobra
		const TCHAR* Word = Art->Kind == EJRPGArtKind::Super ? TEXT("super")
			: Art->Kind == EJRPGArtKind::Miracle ? TEXT("miracle")
			: ActionLearnedArts.Contains(Step.ArtKey) ? TEXT("new") : TEXT("hyper");
		SetArtCaption(FString::Printf(TEXT("{banner:'%s'}"), Word));
		return;
	}
	// O DT_Arts distingue as linhas pelo nome ("Tornado Flame (Hyper)", "Power Slash (finisher)", "Rolling Combo 2"); na tela não
	FString Name = UArtsSubsystem::GetArtDisplayName(Step.ArtKey).ToString();
	int32 Cut = INDEX_NONE;
	if (Name.FindChar(TEXT('('), Cut))
	{
		Name.LeftInline(Cut);
		Name.TrimEndInline();
	}
	if (Art->Kind == EJRPGArtKind::Part && Name.FindLastChar(TEXT(' '), Cut) && Name.Mid(Cut + 1).IsNumeric())
	{
		Name.LeftInline(Cut);
	}
	SetArtCaption(FString::Printf(TEXT("{name:%s}"), *JRPGWebUI::ToJSStringLiteral(Name)));
}

void UJRPGBattleUISubsystem::SetArtCaption(const FString& JSArgument)
{
	UWebUISubsystem* WebUI = GetWebUI();
	if (!WebUI || JSArgument == ArtCaption)
	{
		return;
	}
	ArtCaption = JSArgument;
	WebUI->CallBattleHUD(FString::Printf(TEXT("art(%s)"), *JSArgument));
}

void UJRPGBattleUISubsystem::UpdateHitNumbers()
{
	const UBattleSubsystem* Battle = GetBattle();
	const UWorld* World = GetWorld();
	if (HitNumbers.Num() == 0 || !Battle || Battle->GetPresentationFrame() == LastHitNumberFrame)
	{
		return;
	}
	const UJRPGBattleSceneSubsystem* Scene = World->GetSubsystem<UJRPGBattleSceneSubsystem>();
	const AJRPGBattleArena* Arena = Scene ? Scene->GetArena() : nullptr;
	const APlayerController* PC = World->GetFirstPlayerController();
	UWebUISubsystem* WebUI = GetWebUI();
	FVector2D Viewport(0.0, 0.0);
	if (GEngine && GEngine->GameViewport)
	{
		GEngine->GameViewport->GetViewportSize(Viewport);
	}
	if (!Arena || !PC || !PC->PlayerCameraManager || !WebUI || Viewport.X <= 1.0 || Viewport.Y <= 1.0)
	{
		return;
	}
	LastHitNumberFrame = Battle->GetPresentationFrame();

	// As medidas do original: o timer anda 16 por vsync e o número morre no quadro 37; o tamanho e as beiras em linhas de 240
	constexpr int32 TimerStep = 16;
	constexpr int32 LifeFrames = 37;
	constexpr double ScreenRows = 240.0;
	constexpr double MaxCell = 24.0;
	constexpr double TopRow = 32.0;
	// Uma unidade de câmera é 1/4 da do mundo (a escala 4 do palco da luta), como na AJRPGBattleCamera::CameraUnitsToCm
	const double WorldCm = Arena->OriginalCmPerUnit;
	const double ViewCm = WorldCm / 4.0;
	const double PixelsPerRow = Viewport.Y / ScreenRows;
	const FVector CameraRight = FRotationMatrix(PC->PlayerCameraManager->GetCameraRotation()).GetScaledAxis(EAxis::Y);

	FString List;
	for (int32 i = 0; i < HitNumbers.Num(); ++i)
	{
		const FHitNumber& Number = HitNumbers[i];
		const int32 Age = FMath::Max(LastHitNumberFrame - Number.StartFrame, 0);
		const AJRPGBattlePawn* Pawn = Arena->GetPawnForSlot(Number.Slot);
		if (Age >= LifeFrames || !Pawn)
		{
			HitNumbers.RemoveAt(i--);
			continue;
		}
		// Nasce na metade da altura do centro do corpo e sobe 3/2 do timer; o meio lado é metade do timer já com o passo do quadro
		FVector Anchor = Pawn->GetBodyLocation();
		Anchor.Z += Pawn->GetBodyHeightCm() * 0.5 - Pawn->GetSimpleCollisionHalfHeight() + Age * TimerStep * 1.5 * WorldCm;
		const int32 Timer = (Age + 1) * TimerStep;
		FVector2D Centre;
		FVector2D Side;
		if (!PC->ProjectWorldLocationToScreen(Anchor, Centre, false)
			|| !PC->ProjectWorldLocationToScreen(Anchor + CameraRight * (Timer * 0.5 * ViewCm), Side, false))
		{
			continue;   // atrás da câmera neste quadro
		}
		const double Cell = FMath::Clamp(2.0 * FVector2D::Distance(Centre, Side) / PixelsPerRow, FMath::Clamp(Timer / 32.0, 1.0, 12.0), MaxCell);
		const double Top = FMath::Max(Centre.Y / PixelsPerRow - Cell * 0.5, TopRow);
		List += FString::Printf(TEXT("%s{id:%d,value:%d,x:%.5f,y:%.5f,h:%.5f}"), List.IsEmpty() ? TEXT("") : TEXT(","), Number.Id, Number.Value,
			Centre.X / Viewport.X, Top / ScreenRows, Cell / ScreenRows);
	}
	WebUI->CallBattleHUD(FString::Printf(TEXT("numbers([%s])"), *List));
}

void UJRPGBattleUISubsystem::ClearHitNumbers()
{
	if (HitNumbers.Num() == 0)
	{
		return;
	}
	HitNumbers.Reset();
	if (UWebUISubsystem* WebUI = GetWebUI())
	{
		WebUI->CallBattleHUD(TEXT("numbers([])"));
	}
}

void UJRPGBattleUISubsystem::HideCombatHUD()
{
	if (!bCombatHUDUp)
	{
		return;
	}
	bCombatHUDUp = false;
	if (UWebUISubsystem* WebUI = GetWebUI())
	{
		WebUI->CallBattleHUD(TEXT("combatHide()"));
	}
}

void UJRPGBattleUISubsystem::HandleSceneAssembled(AJRPGBattleArena* Arena, const TArray<AJRPGBattlePawn*>& Pawns)
{
	// Com a abertura rodando, o menu espera o fim dela (HandleIntroStage None): nenhum prompt debaixo da varredura nem dos nomes
	const UJRPGBattleSceneSubsystem* Scene = GetWorld() ? GetWorld()->GetSubsystem<UJRPGBattleSceneSubsystem>() : nullptr;
	if (Scene && Scene->GetIntroStage() != EJRPGBattleIntroStage::None)
	{
		return;
	}
	bSceneUp = true;
	TryShowMenu();
}

void UJRPGBattleUISubsystem::HandleIntroStage(EJRPGBattleIntroStage Stage)
{
	switch (Stage)
	{
	case EJRPGBattleIntroStage::Sweep:
		{
			// As tarjas de um chefe entram junto com a câmera; o nome dele vem depois da varredura (Names)
			const UBattleSubsystem* Battle = GetBattle();
			UWebUISubsystem* WebUI = GetWebUI();
			const bool bBoss = Battle && Battle->IsInBattle() && Battle->GetCombatants().ContainsByPredicate([](const FJRPGCombatant& C)
			{
				FJRPGEnemyData Row;
				return C.Side == EJRPGBattleSide::Enemy && UJRPGEncounterLibrary::GetEnemyData(C.Key, Row) && Row.bIsBoss;
			});
			if (bUIEnabled && WebUI && bBoss)
			{
				WebUI->CallBattleHUD(TEXT("introBars()"));
				bIntroBannerUp = true;
			}
			break;
		}
	case EJRPGBattleIntroStage::Names:
		ShowIntroBanner();
		break;
	case EJRPGBattleIntroStage::None:
		HideIntroBanner();
		if (bFightOn)
		{
			bSceneUp = true;
			TryShowMenu();
		}
		break;
	default:
		break;
	}
}

void UJRPGBattleUISubsystem::ShowIntroBanner()
{
	UWorld* World = GetWorld();
	UBattleSubsystem* Battle = GetBattle();
	UWebUISubsystem* WebUI = GetWebUI();
	const UJRPGBattleSceneSubsystem* Scene = World ? World->GetSubsystem<UJRPGBattleSceneSubsystem>() : nullptr;
	const AJRPGBattleArena* Arena = Scene ? Scene->GetArena() : nullptr;
	if (!bUIEnabled || !World || !Battle || !Battle->IsInBattle() || !WebUI)
	{
		return;
	}

	// Onde um ponto do mundo cai na tela, em fração da largura (o JS põe no canvas dele). O original centra pelo X de mundo do grupo,
	// que com a câmera do caso 2 (de trás da party, giro 0) é o mesmo que a posição na tela
	APlayerController* PC = World->GetFirstPlayerController();
	FVector2D ViewportSize(1.0, 1.0);
	if (GEngine && GEngine->GameViewport)
	{
		GEngine->GameViewport->GetViewportSize(ViewportSize);
	}
	auto ScreenX = [PC, &ViewportSize](const FVector& Where) -> double
	{
		FVector2D Screen;
		if (PC && ViewportSize.X > 1.0 && PC->ProjectWorldLocationToScreen(Where, Screen, false))
		{
			return FMath::Clamp(Screen.X / ViewportSize.X, 0.0, 1.0);
		}
		return 0.5;
	};

	// Um rótulo por grupo de inimigos iguais em slots seguidos (o original corre os quatro ids e junta os iguais em sequência): o
	// nome do primeiro, e "* N" quando há mais
	struct FGroup
	{
		FName Key;
		FString Name;
		int32 Count = 0;
		FVector Sum = FVector::ZeroVector;
		int32 Placed = 0;
	};
	TArray<FGroup> Groups;
	FString Leader;
	int32 PartyCount = 0;
	for (const FJRPGCombatant& C : Battle->GetCombatants())
	{
		if (C.Side != EJRPGBattleSide::Enemy)
		{
			// O líder é o primeiro assento da party (DAT_8007BD10[0]); a linha fala do time quando há um segundo
			if (PartyCount++ == 0)
			{
				Leader = HeroDisplayName(C.Key);
			}
			continue;
		}
		if (!C.bAlive)
		{
			continue;
		}
		if (Groups.Num() == 0 || Groups.Last().Key != C.Key)
		{
			FGroup& Group = Groups.AddDefaulted_GetRef();
			Group.Key = C.Key;
			FJRPGEnemyData Row;
			Group.Name = UJRPGEncounterLibrary::GetEnemyData(C.Key, Row) && !Row.DisplayName.IsEmpty() ? Row.DisplayName.ToString() : C.Key.ToString();
		}
		FGroup& Group = Groups.Last();
		++Group.Count;
		if (const AJRPGBattlePawn* Pawn = Arena ? Arena->GetPawnForSlot(C.SlotIndex) : nullptr)
		{
			Group.Sum += Pawn->GetBodyLocation();
			++Group.Placed;
		}
	}

	FString GroupsJS;
	for (const FGroup& Group : Groups)
	{
		const FString Label = Group.Count > 1 ? FString::Printf(TEXT("%s * %d"), *Group.Name, Group.Count) : Group.Name;
		const double X = Group.Placed > 0 ? ScreenX(Group.Sum / Group.Placed) : 0.5;
		GroupsJS += FString::Printf(TEXT("%s{name:%s,x:%s,%s}"), GroupsJS.IsEmpty() ? TEXT("") : TEXT(","), *JRPGWebUI::ToJSStringLiteral(Label),
			*FString::SanitizeFloat(X), *EnemyTraitsJS(Group.Key));
	}

	// A linha de formação (as strings do PROT 0898 em 0x801F4CD8 / 0x801F4CF8 / 0x801F4D10)
	FString Line;
	switch (Battle->GetState().FormationAdvantage)
	{
	case 1:
		Line = TEXT("Ambushed!");
		break;
	case 2:
		Line = PartyCount > 1 ? FString::Printf(TEXT("%s's team surprised the enemy."), *Leader)
			: FString::Printf(TEXT("%s surprised the enemy."), *Leader);
		break;
	default:
		break;
	}

	WebUI->CallBattleHUD(FString::Printf(TEXT("intro({groups:[%s],line:%s})"), *GroupsJS, *JRPGWebUI::ToJSStringLiteral(Line)));
	bIntroBannerUp = true;
}

void UJRPGBattleUISubsystem::HideIntroBanner()
{
	if (!bIntroBannerUp)
	{
		return;
	}
	bIntroBannerUp = false;
	if (UWebUISubsystem* WebUI = GetWebUI())
	{
		WebUI->CallBattleHUD(TEXT("introHide()"));
	}
}

void UJRPGBattleUISubsystem::HandleSlotChanged(int32 Slot, EJRPGBattleStage Stage)
{
	// O próprio envio do Begin muda o slot a cada comando aceito: nada abre nem fecha no meio dele
	if (!bFightOn || bCommitting)
	{
		return;
	}

	if (Stage == EJRPGBattleStage::Commands && Slot >= 0)
	{
		if (!bMenuUp)
		{
			// A fase de comandos de uma rodada nova
			TryShowMenu();
			return;
		}
		// O menu está de pé e o núcleo mudou por fora (o comando de console, por exemplo): se quem falta mudou, recomeça
		const UBattleSubsystem* Battle = GetBattle();
		if (Battle && Battle->IsInBattle())
		{
			const FJRPGBattleMenuContext Fresh = BuildContext(*Battle);
			if (Fresh.HeroSlotsNeedingCommand() != Menu.GetPlan().HeroSlots)
			{
				UE_LOG(LogTemp, Log, TEXT("BattleUI: os comandos mudaram por fora do menu — ele recomeça na tela inicial"));
				Menu.BeginRound(Fresh);
				if (Menu.GetPlan().IsEmpty())
				{
					HideMenu();
				}
				else
				{
					Render();
				}
			}
		}
		return;
	}

	if (Stage == EJRPGBattleStage::Finished)
	{
		// A tela de resultados vai abrir por cima
		HideCombatHUD();
	}
	// A rodada toca (Execution) ou a luta acabou: a UI sai de cena
	HideMenu();
}

void UJRPGBattleUISubsystem::HandleCommandRefused(int32 Slot, const FString& Why)
{
	// Guardado para o CommitPlan mostrar o motivo na tela
	LastRefusal = Why;
}

// ---------------------------------------------------------------------------------------------
// Mostrar e esconder
// ---------------------------------------------------------------------------------------------

void UJRPGBattleUISubsystem::TryShowMenu()
{
	if (!bUIEnabled || !bFightOn || !bSceneUp || bMenuUp || bCommitting)
	{
		return;
	}
	UBattleSubsystem* Battle = GetBattle();
	if (!Battle || !Battle->IsInBattle() || Battle->GetState().Stage != EJRPGBattleStage::Commands || Battle->GetActiveSlot() < 0)
	{
		return;
	}

	Menu.BeginRound(BuildContext(*Battle));
	if (Menu.GetPlan().IsEmpty())
	{
		// Ninguém para comandar (os heróis são da IA): a rodada anda sem a tela
		return;
	}

	UWebUISubsystem* WebUI = GetWebUI();
	if (!WebUI || !WebUI->OpenBattleUI())
	{
		// A WebUI está ocupada (o menu de pausa aberto, por exemplo): o prompt de debug e o console seguem valendo
		UE_LOG(LogTemp, Warning, TEXT("BattleUI: a WebUI não abriu o menu da luta — use os comandos JRPG.Battle.* (Docs/Guides/BATTLE.md)"));
		return;
	}
	bMenuUp = true;
	if (UJRPGBattleSceneSubsystem* Scene = GetWorld()->GetSubsystem<UJRPGBattleSceneSubsystem>())
	{
		Scene->SetDebugPromptSuppressed(true);
	}
	Render();
	if (Menu.IsAutoPending())
	{
		StartAutoTimer();
	}
}

void UJRPGBattleUISubsystem::HideMenu()
{
	if (UWorld* World = GetWorld())
	{
		World->GetTimerManager().ClearTimer(AutoTimer);
	}
	if (!bMenuUp)
	{
		return;
	}
	bMenuUp = false;
	Menu.ClearAutoPending();
	if (UWebUISubsystem* WebUI = GetWebUI())
	{
		WebUI->CloseBattleUI();
	}
	if (UWorld* World = GetWorld())
	{
		if (UJRPGBattleSceneSubsystem* Scene = World->GetSubsystem<UJRPGBattleSceneSubsystem>())
		{
			Scene->SetDebugPromptSuppressed(false);
		}
	}
}

void UJRPGBattleUISubsystem::Render(const TCHAR* Sfx)
{
	if (!bMenuUp)
	{
		return;
	}
	if (UWebUISubsystem* WebUI = GetWebUI())
	{
		WebUI->UpdateBattleUI(Menu.BuildViewJS(Sfx));
	}
}

// ---------------------------------------------------------------------------------------------
// A foto da rodada
// ---------------------------------------------------------------------------------------------

FJRPGBattleMenuContext UJRPGBattleUISubsystem::BuildContext(const UBattleSubsystem& Battle) const
{
	FJRPGBattleMenuContext Ctx;
	const FJRPGBattleState& State = Battle.GetState();
	Ctx.Round = State.Round;
	Ctx.PlayerIndex = LocalPlayerIndex;
	// A luta roteirizada não se foge (a regra do núcleo: FJRPGBattleSetup::bScriptedFight)
	Ctx.bCanEscape = !State.bScriptedFight;

	const UDataTable* Characters = UCoreSubsystem::ResolveDataTable(TEXT("DT_Characters"));
	const TMap<int32, FString> Labels = EnemyLabels(Battle.GetCombatants());

	for (const FJRPGCombatant& C : Battle.GetCombatants())
	{
		if (C.Side == EJRPGBattleSide::Enemy)
		{
			FJRPGBattleMenuEnemy& Enemy = Ctx.Enemies.AddDefaulted_GetRef();
			Enemy.Slot = C.SlotIndex;
			Enemy.Key = C.Key;
			Enemy.Name = Labels.FindRef(C.SlotIndex);
			Enemy.bAlive = C.bAlive;
			continue;
		}

		FJRPGBattleMenuHero Hero;
		Hero.Slot = C.SlotIndex;
		Hero.Key = C.Key;
		Hero.Name = C.Key.ToString();
		Hero.Level = C.Level;
		Hero.HP = C.HP;
		Hero.MaxHP = C.MaxHP;
		Hero.MP = C.MP;
		Hero.MaxMP = C.MaxMP;
		Hero.AP = C.AP;
		Hero.MaxAP = FMath::Max(C.MaxAP, 1);
		Hero.Gauge = C.CommandGauge;
		Hero.bSpiritGauge = C.MaxCommandGauge > 0 && C.CommandGauge > C.MaxCommandGauge;
		Hero.ButtonCost = C.ButtonCost;
		Hero.bLeftHanded = C.bLeftHanded;
		Hero.bHasWeapon = C.bHasWeapon;
		Hero.bHasRaSeru = C.bHasRaSeru;
		Hero.bAlive = C.bAlive;
		// Só os heróis deste jogador, ainda sem comando nesta rodada, entram no buffer (o dono do slot é conferido pelo núcleo)
		Hero.bNeedsCommand = C.bAlive && C.OwnerPlayer == LocalPlayerIndex && State.Commands.IsValidIndex(C.SlotIndex)
			&& State.Commands[C.SlotIndex].Kind == EJRPGBattleCommandKind::None;

		if (const FCharacterData* Row = Characters ? Characters->FindRow<FCharacterData>(C.Key, TEXT("BattleUI"), false) : nullptr)
		{
			if (!Row->DisplayName.IsEmpty())
			{
				Hero.Name = Row->DisplayName.ToString();
			}
			Hero.RaSeruName = Row->RaSeru.IsNone() ? FString() : Row->RaSeru.ToString();
		}

		// As Artes Regulares que ele conhece: o que a tática Aggressive pode escolher (as Hyper / Super gastam AP)
		TArray<FName> ArtKeys = C.KnownArts;
		for (const FName& ArtKey : UJRPGArtSequenceLibrary::HeroArts(C.Key, false))
		{
			ArtKeys.AddUnique(ArtKey);
		}
		for (const FName& ArtKey : ArtKeys)
		{
			const FJRPGArtData* Art = UArtsSubsystem::FindHeroArt(C.Key, ArtKey);
			const bool bKnown = C.KnownArts.Contains(ArtKey);
			if (Art && bKnown && Art->Kind == EJRPGArtKind::Regular && !Art->Command.IsEmpty())
			{
				Hero.KnownArtCommands.Add(Art->Command);
			}
			// A lista de consulta (o painel do Triângulo): toda Art que se digita (as Parts não). As Regulares que ele ainda pode
			// aprender digitando vão marcadas, para a barra mostrar "???" quando saírem
			const bool bLearnable = Art && Art->Kind == EJRPGArtKind::Regular && C.LearnOnUseChance > 0
				&& UJRPGArtsRules::EffectiveUnlock(*Art) == EJRPGArtUnlock::OnUse;
			if (Art && (bKnown || bLearnable) && Art->Kind != EJRPGArtKind::Part && !Art->Command.IsEmpty())
			{
				FJRPGBattleMenuArt& Entry = Hero.ArtList.AddDefaulted_GetRef();
				Entry.Name = Art->DisplayName.IsEmpty() ? ArtKey.ToString() : Art->DisplayName.ToString();
				Entry.Kind = Art->Kind;
				Entry.bKnown = bKnown;
				Entry.bCost = Art->Kind != EJRPGArtKind::Regular;
				Entry.AP = Entry.bCost ? Art->APCost : Art->APGain;
				Entry.Buttons = Art->Command;
			}
		}
		// A ordem do painel: a Miracle sempre no topo, depois as Hyper, as Super e as Regulares; em cada grupo, mais AP primeiro
		auto GroupOf = [](EJRPGArtKind Kind)
		{
			switch (Kind)
			{
			case EJRPGArtKind::Miracle: return 0;
			case EJRPGArtKind::Hyper:   return 1;
			case EJRPGArtKind::Super:   return 2;
			default:                    return 3;
			}
		};
		Hero.ArtList.StableSort([&GroupOf](const FJRPGBattleMenuArt& A, const FJRPGBattleMenuArt& B)
		{
			const int32 GA = GroupOf(A.Kind);
			const int32 GB = GroupOf(B.Kind);
			if (GA != GB)
			{
				return GA < GB;
			}
			if (A.AP != B.AP)
			{
				return A.AP > B.AP;
			}
			return A.Name < B.Name;
		});
		Ctx.Heroes.Add(Hero);
	}
	return Ctx;
}

// ---------------------------------------------------------------------------------------------
// Os apertos
// ---------------------------------------------------------------------------------------------

void UJRPGBattleUISubsystem::HandleUIInput(const FString& Action, int32 A, int32 B)
{
	// Nada vindo da UI vale sem o menu de pé; os índices são conferidos dentro do menu (regra 22)
	if (!bMenuUp || bCommitting)
	{
		return;
	}

	FJRPGBattleMenuResult Result;
	if (Action == TEXT("pick"))
	{
		Result = Menu.Pick(A, B);
	}
	else if (Action == TEXT("up"))
	{
		Result = Menu.Press(EJRPGBattleMenuKey::Up);
	}
	else if (Action == TEXT("down"))
	{
		Result = Menu.Press(EJRPGBattleMenuKey::Down);
	}
	else if (Action == TEXT("left"))
	{
		Result = Menu.Press(EJRPGBattleMenuKey::Left);
	}
	else if (Action == TEXT("right"))
	{
		Result = Menu.Press(EJRPGBattleMenuKey::Right);
	}
	else if (Action == TEXT("confirm"))
	{
		Result = Menu.Press(EJRPGBattleMenuKey::Confirm);
	}
	else if (Action == TEXT("cancel"))
	{
		Result = Menu.Press(EJRPGBattleMenuKey::Cancel);
	}
	else
	{
		UE_LOG(LogTemp, Warning, TEXT("BattleUI: ação '%s' desconhecida — ignorada"), *Action);
		return;
	}
	ApplyResult(Result);
}

void UJRPGBattleUISubsystem::ApplyResult(const FJRPGBattleMenuResult& Result)
{
	switch (Result.Request)
	{
	case EJRPGBattleMenuRequest::Commit:
		CommitPlan();
		return;
	case EJRPGBattleMenuRequest::Escape:
		DoEscape();
		return;
	case EJRPGBattleMenuRequest::AutoRound:
		RunAutoRound();
		return;
	case EJRPGBattleMenuRequest::AutoOff:
		if (UWorld* World = GetWorld())
		{
			World->GetTimerManager().ClearTimer(AutoTimer);
		}
		break;
	default:
		break;
	}
	if (Result.bChanged || (Result.Sfx && Result.Sfx[0] != TEXT('\0')))
	{
		Render(Result.Sfx);
	}
}

void UJRPGBattleUISubsystem::CommitPlan()
{
	UBattleSubsystem* Battle = GetBattle();
	if (!Battle || !Battle->IsInBattle())
	{
		HideMenu();
		return;
	}

	LastRefusal.Reset();
	bCommitting = true;
	int32 RefusedIndex = INDEX_NONE;
	// Em ordem, um a um, COM O JOGADOR LOCAL (o comando já leva o PlayerIndex dele): o núcleo confere o dono (regra 22)
	const int32 Accepted = Menu.GetPlan().Commit([Battle](const FJRPGBattleCommand& Chosen)
	{
		return Battle->SubmitCommand(Chosen);
	}, &RefusedIndex);
	bCommitting = false;

	const bool bWholePlan = Accepted == Menu.GetPlan().Num() && Menu.GetPlan().Num() > 0;
	const EJRPGBattleStage Stage = Battle->GetState().Stage;
	if (Battle->IsInBattle() && Stage == EJRPGBattleStage::Commands && Battle->GetActiveSlot() >= 0)
	{
		// Alguém ficou sem comando (o núcleo recusou um, ou a rodada ainda espera outro): recomeça só com quem falta,
		// com o motivo na tela, e o auto desligado (não vai repetir a recusa sozinho)
		const FString Why = !LastRefusal.IsEmpty() ? LastRefusal : FString(TEXT("The command was not accepted."));
		UE_LOG(LogTemp, Warning, TEXT("BattleUI: o núcleo aceitou %d de %d comandos — %s"), Accepted, Menu.GetPlan().Num(), *Why);
		Menu.TurnAutoOff();
		Menu.BeginRound(BuildContext(*Battle));
		Menu.Refusal = Why;
		if (Menu.GetPlan().IsEmpty())
		{
			HideMenu();
		}
		else
		{
			Render(TEXT("Cancel"));
		}
		return;
	}
	if (!bWholePlan)
	{
		UE_LOG(LogTemp, Warning, TEXT("BattleUI: o plano foi mandado incompleto (%d de %d), mas a rodada já seguiu"), Accepted, Menu.GetPlan().Num());
	}
	// A rodada toca (ou a luta acabou): a UI sai e volta na próxima fase de comandos
	HideMenu();
}

void UJRPGBattleUISubsystem::RunAutoRound()
{
	if (UWorld* World = GetWorld())
	{
		World->GetTimerManager().ClearTimer(AutoTimer);
	}
	Menu.ClearAutoPending();
	if (!Menu.PlanAuto())
	{
		// Sem alvo ou sem comando possível: o auto não segura a luta, volta ao manual
		UE_LOG(LogTemp, Warning, TEXT("BattleUI: o auto não conseguiu montar a rodada — volta ao manual"));
		Menu.TurnAutoOff();
		Menu.Refusal = TEXT("Auto-battle could not plan the round.");
		Render(TEXT("Cancel"));
		return;
	}
	CommitPlan();
}

void UJRPGBattleUISubsystem::DoEscape()
{
	UBattleSubsystem* Battle = GetBattle();
	if (!Battle || !Battle->IsInBattle())
	{
		return;
	}
	// Quem decide é o núcleo, não a tela (regra 39): a luta roteirizada não foge nem se o payload disser que sim
	if (Battle->GetState().bScriptedFight)
	{
		Menu.BeginRound(BuildContext(*Battle));
		Menu.Refusal = TEXT("There is no escaping this fight.");
		Render(TEXT("Cancel"));
		return;
	}
	// TODO(Fase 7): o sorteio da fuga do original (FUN_801E791C: a party (SPD*3)>>1 + o HP que falta >>4 contra os inimigos
	// SPD + o HP que falta >>5, dois sorteios). Até lá a fuga sempre dá certo e termina a luta como Escaped
	// (BATTLE_ROADMAP.md › Phase 7 › Escape).
	UE_LOG(LogTemp, Log, TEXT("BattleUI: fuga escolhida — a luta termina como Escaped (sem o sorteio da fuga ainda)"));
	Battle->EndBattle(EJRPGBattleResult::Escaped);
}

// ---------------------------------------------------------------------------------------------
// O auto
// ---------------------------------------------------------------------------------------------

void UJRPGBattleUISubsystem::StartAutoTimer()
{
	UWorld* World = GetWorld();
	if (!World)
	{
		return;
	}
	World->GetTimerManager().ClearTimer(AutoTimer);
	if (AutoStartDelay <= 0.0f)
	{
		RunAutoRound();
		return;
	}
	World->GetTimerManager().SetTimer(AutoTimer, FTimerDelegate::CreateUObject(this, &UJRPGBattleUISubsystem::OnAutoTimer), AutoStartDelay, false);
}

void UJRPGBattleUISubsystem::OnAutoTimer()
{
	// O jogador pode ter cancelado (o auto desligou) ou a luta ter mudado nesse meio-tempo
	if (bMenuUp && Menu.IsAutoPending())
	{
		RunAutoRound();
	}
}
