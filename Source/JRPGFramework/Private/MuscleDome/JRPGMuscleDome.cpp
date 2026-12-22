#include "MuscleDome/JRPGMuscleDome.h"
#include "Arts/ArtsData.h"
#include "Arts/JRPGArtSequence.h"
#include "Battle/BattleSubsystem.h"
#include "Battle/JRPGBattleArena.h"
#include "Battle/JRPGBattleSceneSubsystem.h"
#include "Battle/JRPGBattleWaves.h"
#include "Components/BillboardComponent.h"
#include "Components/MeshComponent.h"
#include "Core/CoreSubsystem.h"
#include "Dom/JsonObject.h"
#include "Engine/GameInstance.h"
#include "Engine/Texture2D.h"
#include "Engine/World.h"
#include "GameFramework/PlayerController.h"
#include "Kismet/GameplayStatics.h"
#include "Materials/MaterialInstanceDynamic.h"
#include "Materials/MaterialInterface.h"
#include "Misc/FileHelper.h"
#include "Party/PartySubsystem.h"
#include "Serialization/JsonReader.h"
#include "Serialization/JsonSerializer.h"
#include "TimerManager.h"
#include "UI/WebUIScripting.h"
#include "UI/WebUISubsystem.h"
#include "UObject/ConstructorHelpers.h"

namespace
{
	// Os tetos que a corrida pode subir (a AGL nunca: é o máximo de art blocks)
	const TCHAR* const RaisedStats[] = { TEXT("HP"), TEXT("MP"), TEXT("ATK"), TEXT("UDF"), TEXT("LDF"), TEXT("SPD"), TEXT("INT") };
	constexpr int32 RaisedHPCap = 99999;
	constexpr int32 RaisedStatCap = 9999;

	// O reforço do curso entra nestes (o MP e o INT não: sem magia no Muscle Dome)
	const TCHAR* const BonusStats[] = { TEXT("HP"), TEXT("ATK"), TEXT("UDF"), TEXT("LDF"), TEXT("SPD") };

	// O HP que o round vencido devolve (o original, FUN_801D1184): [8, 12, 4, 2][resultado] — o que escolhe o índice ainda
	// não foi achado no RE; vale o 0 (a vitória comum), como no simulador da parte 7
	constexpr int32 OutcomePercent = 8;

	// Quantas vezes (de 0,25 s) uma tela espera a UI poder abrir: a luta fechando a seção dela
	constexpr int32 MaxScreenRetries = 40;

	FString Lower(FName Key)
	{
		return Key.ToString().ToLower();
	}

	FString CourseKindToJS(EJRPGMuscleDomeCourseKind Kind)
	{
		switch (Kind)
		{
		case EJRPGMuscleDomeCourseKind::Boss:   return TEXT("boss");
		case EJRPGMuscleDomeCourseKind::Custom: return TEXT("custom");
		default:                                return TEXT("");
		}
	}

	// Um índice que veio do JS: só dígitos (regra 22 — nada do JS é confiado)
	bool ParseIndex(const FString& Text, int32& Out)
	{
		if (Text.IsEmpty() || Text.Len() > 4 || !Text.IsNumeric() || Text.Contains(TEXT(".")) || Text.StartsWith(TEXT("-")))
		{
			return false;
		}
		Out = FCString::Atoi(*Text);
		return true;
	}

	FJRPGMuscleDomeCourse MakeCourse(const TCHAR* Key, EJRPGMuscleDomeCourseKind Kind, int32 Stars, const TCHAR* Waves,
		int32 ScoreMultiplier, int32 Vahn, int32 Noa, int32 Gala)
	{
		FJRPGMuscleDomeCourse Course;
		Course.Key = Key;
		Course.Kind = Kind;
		Course.Stars = Stars;
		Course.WavesFile = Waves;
		Course.ScoreMultiplier = ScoreMultiplier;
		if (Vahn > 0)
		{
			Course.Levels.Add(TEXT("Vahn"), Vahn);
			Course.Levels.Add(TEXT("Noa"), Noa);
			Course.Levels.Add(TEXT("Gala"), Gala);
		}
		return Course;
	}

	void SetPar(FJRPGMuscleDomeCourse& Course, const TCHAR* Fighter, TArray<int32> Turns)
	{
		Course.Par.Add(Fighter).Turns = MoveTemp(Turns);
	}
}

AJRPGMuscleDome::AJRPGMuscleDome()
{
	PrimaryActorTick.bCanEverTick = false;

	SetRootComponent(CreateDefaultSubobject<USceneComponent>(TEXT("Root")));
#if WITH_EDITORONLY_DATA
	EditorIcon = CreateEditorOnlyDefaultSubobject<UBillboardComponent>(TEXT("EditorIcon"));
	if (EditorIcon)
	{
		static ConstructorHelpers::FObjectFinderOptional<UTexture2D> Icon(TEXT("/Engine/EditorResources/S_Trigger.S_Trigger"));
		EditorIcon->Sprite = Icon.Get();
		EditorIcon->SetupAttachment(GetRootComponent());
		EditorIcon->SetHiddenInGame(true);
		EditorIcon->bIsScreenSizeScaled = true;
	}
#endif

	Fighters = { TEXT("Vahn"), TEXT("Noa"), TEXT("Gala") };

	// Os levels e os reforços da parte 7 (Extras/muscle_dome_sim.py, metas 85 / 70 / 45 / 25% de vitória) e a pontuação
	// própria: o multiplicador do curso e o par de turnos de cada round (muscle_dome_sim.py --par; o PAR de lá)
	using EKind = EJRPGMuscleDomeCourseKind;
	FJRPGMuscleDomeCourse& Beginner = Courses.Add_GetRef(MakeCourse(TEXT("beginner"), EKind::Plain, 1, TEXT("Data/Waves/md_beginner.json"),
		1, 44, 43, 41));
	SetPar(Beginner, TEXT("Vahn"), { 1, 1, 1, 1, 1, 3, 1, 8 });
	SetPar(Beginner, TEXT("Noa"), { 1, 1, 1, 1, 2, 3, 1, 5 });
	SetPar(Beginner, TEXT("Gala"), { 1, 1, 1, 1, 1, 4, 1, 7 });

	FJRPGMuscleDomeCourse& Expert = Courses.Add_GetRef(MakeCourse(TEXT("expert"), EKind::Plain, 2, TEXT("Data/Waves/md_expert.json"),
		2, 44, 43, 42));
	SetPar(Expert, TEXT("Vahn"), { 1, 1, 4, 3, 2, 1, 1, 7 });
	SetPar(Expert, TEXT("Noa"), { 1, 1, 3, 2, 2, 1, 1, 5 });
	SetPar(Expert, TEXT("Gala"), { 1, 1, 3, 3, 2, 1, 1, 7 });

	FJRPGMuscleDomeCourse& Master = Courses.Add_GetRef(MakeCourse(TEXT("master"), EKind::Plain, 3, TEXT("Data/Waves/md_master.json"),
		4, 143, 174, 133));
	Master.bRaiseStatCaps = true;
	SetPar(Master, TEXT("Vahn"), { 1, 1, 1, 1, 1, 1, 2, 3, 2, 2, 2, 5, 7 });
	SetPar(Master, TEXT("Noa"), { 1, 1, 1, 2, 1, 1, 3, 3, 2, 2, 3, 5, 8 });
	SetPar(Master, TEXT("Gala"), { 1, 1, 1, 2, 1, 1, 3, 3, 2, 2, 2, 5, 7 });

	FJRPGMuscleDomeCourse& Boss = Courses.Add_GetRef(MakeCourse(TEXT("boss"), EKind::Boss, 0, TEXT("Data/Waves/md_boss.json"),
		8, 300, 300, 300));
	Boss.bRaiseStatCaps = true;
	Boss.Bonus.Add(TEXT("Vahn"), 80);
	Boss.Bonus.Add(TEXT("Noa"), 95);
	Boss.Bonus.Add(TEXT("Gala"), 65);
	SetPar(Boss, TEXT("Vahn"), { 1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 2, 3, 5 });
	SetPar(Boss, TEXT("Noa"), { 1, 1, 1, 2, 1, 1, 1, 2, 1, 1, 1, 2, 2, 2, 6 });
	SetPar(Boss, TEXT("Gala"), { 1, 1, 1, 2, 1, 1, 1, 2, 1, 1, 1, 2, 2, 2, 6 });

	Courses.Add(MakeCourse(TEXT("custom"), EKind::Custom, 0, TEXT(""), 0, 0, 0, 0));

	HitCap.Add(TEXT("Vahn"), 14);
	HitCap.Add(TEXT("Noa"), 18);
	HitCap.Add(TEXT("Gala"), 14);
}

// ---------------------------------------------------------------------------------------------
// Ciclo de vida
// ---------------------------------------------------------------------------------------------

void AJRPGMuscleDome::BeginPlay()
{
	Super::BeginPlay();

	if (RankingSecret.IsEmpty())
	{
		UE_LOG(LogTemp, Warning, TEXT("MuscleDome: RankingSecret vazio — o ranking é assinado só com a chave pública do plugin. ")
			TEXT("Defina um segredo no ator, no mapa do jogo."));
	}
	LoadSave();

	// As lutas: o Waves do mapa, ou um nosso (sem começar sozinho)
	if (!Waves)
	{
		AJRPGBattleWaves* Spawned = GetWorld()->SpawnActorDeferred<AJRPGBattleWaves>(AJRPGBattleWaves::StaticClass(), GetActorTransform(), this);
		if (Spawned)
		{
			Spawned->bAutoStart = false;
			Spawned->Arena = Arena;
			Spawned->BattleMusic = BattleMusic;
			Spawned->FinishSpawning(GetActorTransform());
			OwnWaves = Spawned;
		}
	}
	else if (Waves->bAutoStart)
	{
		UE_LOG(LogTemp, Warning, TEXT("MuscleDome: o Waves %s está com bAutoStart — ele vai rodar as ondas dele sozinho. Desligue."), *Waves->GetName());
	}

	UGameInstance* GI = GetGameInstance();
	if (UBattleSubsystem* Battle = GI ? GI->GetSubsystem<UBattleSubsystem>() : nullptr)
	{
		Battle->OnBattleEnded.AddDynamic(this, &AJRPGMuscleDome::HandleBattleEnded);
	}
	if (UWebUISubsystem* WebUI = GI ? GI->GetSubsystem<UWebUISubsystem>() : nullptr)
	{
		UIActionHandle = WebUI->OnMuscleDomeAction.AddUObject(this, &AJRPGMuscleDome::HandleUIAction);
	}
	if (UJRPGBattleSceneSubsystem* Scene = GetWorld()->GetSubsystem<UJRPGBattleSceneSubsystem>())
	{
		Scene->OnFieldShown.AddDynamic(this, &AJRPGMuscleDome::HandleFieldShown);
	}
	// A malha da parede só aparece com a UI nela
	if (WallScreen)
	{
		WallScreen->SetActorHiddenInGame(true);
	}

	if (bOpenOnBeginPlay)
	{
		FTimerHandle OpenTimer;
		GetWorldTimerManager().SetTimer(OpenTimer, FTimerDelegate::CreateWeakLambda(this, [this]() { OpenMenu(true); }),
			FMath::Max(OpenDelay, 0.01f), false);
	}
}

void AJRPGMuscleDome::EndPlay(const EEndPlayReason::Type EndPlayReason)
{
	// Saindo no meio de uma corrida: a party da história e os tetos voltam
	if (bRunActive)
	{
		EndRun();
	}
	// O shell (do GameInstance) volta a desenhar na tela
	SetUIOnWall(false);
	GetWorldTimerManager().ClearAllTimersForObject(this);
	if (UJRPGBattleSceneSubsystem* Scene = GetWorld() ? GetWorld()->GetSubsystem<UJRPGBattleSceneSubsystem>() : nullptr)
	{
		Scene->OnFieldShown.RemoveDynamic(this, &AJRPGMuscleDome::HandleFieldShown);
	}
	if (const UGameInstance* GI = GetGameInstance())
	{
		if (UBattleSubsystem* Battle = GI->GetSubsystem<UBattleSubsystem>())
		{
			Battle->OnBattleEnded.RemoveDynamic(this, &AJRPGMuscleDome::HandleBattleEnded);
		}
		if (UWebUISubsystem* WebUI = GI->GetSubsystem<UWebUISubsystem>())
		{
			WebUI->OnMuscleDomeAction.Remove(UIActionHandle);
		}
	}
	Super::EndPlay(EndPlayReason);
}

// ---------------------------------------------------------------------------------------------
// Menu e ações da UI
// ---------------------------------------------------------------------------------------------

void AJRPGMuscleDome::OpenMenu(bool bWithIntro)
{
	if (bRunActive)
	{
		UE_LOG(LogTemp, Warning, TEXT("MuscleDome: OpenMenu ignorado — há uma corrida em andamento."));
		return;
	}
	Phase = EPhase::Menu;
	SetUIOnWall(true);
	ShowScreen(FString::Printf(TEXT("open(%s)"), *BuildOpenPayloadJS(bWithIntro)));
}

void AJRPGMuscleDome::HandleUIAction(const FString& Action, const FString& A, const FString& B)
{
	int32 N = -1;
	if (Action == TEXT("language"))
	{
		SaveLanguage(A);
	}
	else if (Action == TEXT("start"))
	{
		int32 FighterIndex = -1;
		if (Phase != EPhase::Menu || !ParseIndex(A, N) || !ParseIndex(B, FighterIndex) || !StartRun(N, FighterIndex))
		{
			UE_LOG(LogTemp, Warning, TEXT("MuscleDome: 'start' %s %s recusado (fase %d)."), *A, *B, static_cast<int32>(Phase));
			// A UI espera o cartão do round: devolve as placas
			if (!bRunActive)
			{
				Phase = EPhase::Menu;
				ShowScreen(TEXT("menu()"));
			}
		}
	}
	else if (Action == TEXT("round_done"))
	{
		if (Phase == EPhase::RoundCard && ParseIndex(A, N) && N == Round)
		{
			StartFight();
		}
	}
	else if (Action == TEXT("tally_done"))
	{
		if (Phase == EPhase::Tally && ParseIndex(A, N) && N == Round)
		{
			NextRoundOrClear();
		}
	}
	else if (Action == TEXT("clear_done") || Action == TEXT("gameover_done"))
	{
		const bool bClear = Action == TEXT("clear_done");
		if (Phase == EPhase::Result && bCleared == bClear)
		{
			EndRun();
			Phase = EPhase::Menu;
			ShowScreen(bClear ? FString::Printf(TEXT("setRanks(%s); JRPGMuscleDome.menu()"), *BuildRanksJS()) : FString(TEXT("menu()")));
		}
	}
	else
	{
		UE_LOG(LogTemp, Warning, TEXT("MuscleDome: ação '%s' desconhecida."), *Action);
	}
}

// ---------------------------------------------------------------------------------------------
// A corrida
// ---------------------------------------------------------------------------------------------

bool AJRPGMuscleDome::StartRun(int32 InCourseIndex, int32 FighterIndex)
{
	UGameInstance* GI = GetGameInstance();
	UPartySubsystem* Party = GI ? GI->GetSubsystem<UPartySubsystem>() : nullptr;
	UCoreSubsystem* Core = GI ? GI->GetSubsystem<UCoreSubsystem>() : nullptr;
	const UBattleSubsystem* Battle = GI ? GI->GetSubsystem<UBattleSubsystem>() : nullptr;
	AJRPGBattleWaves* W = GetWaves();
	if (!Party || !Core || !Battle || !W || Battle->IsInBattle() || !Courses.IsValidIndex(InCourseIndex) || !Fighters.IsValidIndex(FighterIndex))
	{
		return false;
	}
	const FJRPGMuscleDomeCourse& Course = Courses[InCourseIndex];
	if (Course.Kind == EJRPGMuscleDomeCourseKind::Custom)
	{
		return false;
	}

	// As lutas do curso
	W->WavesFile = Course.WavesFile;
	FString Error;
	if (!W->LoadWavesFile(Error))
	{
		UE_LOG(LogTemp, Error, TEXT("MuscleDome: as ondas do curso '%s' não carregaram: %s"), *Course.Key.ToString(), *Error);
		return false;
	}

	// O que volta no fim da corrida
	SavedRoster = Party->GetPartyStateForSave();
	SavedMaxLevel = Core->GetMaxLevel();
	SavedStatCaps.Reset();
	for (const TCHAR* Stat : RaisedStats)
	{
		SavedStatCaps.Add(Stat, Core->GetStatCap(Stat));
	}
	bRunActive = true;

	if (!BuildFighter(Course, Fighters[FighterIndex]))
	{
		UE_LOG(LogTemp, Error, TEXT("MuscleDome: não deu para montar o lutador %s."), *Fighters[FighterIndex].ToString());
		EndRun();
		return false;
	}

	W->Party = { Fighters[FighterIndex] };
	W->bNoRewards = true;
	CourseIndex = InCourseIndex;
	Fighter = Fighters[FighterIndex];
	Round = 1;
	Rounds = W->Waves.Num();
	Total = 0;
	LastFightHP = 0;
	LastFightMaxHP = 0;
	RunFightSeconds = 0.0;
	RunMaxHit = 0;
	bCleared = false;
	Phase = EPhase::RoundCard;
	UE_LOG(LogTemp, Log, TEXT("MuscleDome: curso %s com %s (%d rounds)."), *Course.Key.ToString(), *Fighter.ToString(), Rounds);
	ShowScreen(FString::Printf(TEXT("roundCard(%d)"), Round));
	return true;
}

bool AJRPGMuscleDome::BuildFighter(const FJRPGMuscleDomeCourse& Course, FName Key)
{
	UGameInstance* GI = GetGameInstance();
	UPartySubsystem* Party = GI ? GI->GetSubsystem<UPartySubsystem>() : nullptr;
	UCoreSubsystem* Core = GI ? GI->GetSubsystem<UCoreSubsystem>() : nullptr;
	if (!Party || !Core)
	{
		return false;
	}

	// Os tetos primeiro: o level e os atributos são presos a eles
	const int32 Level = FMath::Clamp(Course.Levels.FindRef(Key), 1, UCoreSubsystem::AbsoluteMaxLevel);
	if (Level > Core->GetMaxLevel())
	{
		Core->SetMaxLevel(Level);
	}
	if (Course.bRaiseStatCaps)
	{
		for (const TCHAR* Stat : RaisedStats)
		{
			Core->SetStatCap(Stat, FCString::Strcmp(Stat, TEXT("HP")) == 0 ? RaisedHPCap : RaisedStatCap);
		}
	}

	// Sozinho na party, do zero: os atributos do DT_Characters, sem equipamento, e a subida até o level do curso
	Party->ResetParty();
	if (!Party->RecruitCharacter(Key) || !Party->SetMemberLevel(Key, Level))
	{
		return false;
	}

	const int32 Bonus = Course.Bonus.FindRef(Key);
	if (Bonus > 0)
	{
		FJRPGPartyMember Member;
		Party->GetMember(Key, Member);
		// Na ordem de BonusStats
		const int32 Base[] = { Member.MaxHP, Member.ATK, Member.UDF, Member.LDF, Member.SPD };
		for (int32 i = 0; i < UE_ARRAY_COUNT(BonusStats); ++i)
		{
			const int64 Value = static_cast<int64>(Base[i]) * (100 + Bonus) / 100;
			Party->SetMemberStat(Key, BonusStats[i], static_cast<int32>(FMath::Min<int64>(Value, MAX_int32)));
		}
	}

	FJRPGPartyMember* Member = Party->FindMemberForWrite(Key);
	if (!Member)
	{
		return false;
	}
	// Todas as Arts dele (a parte 7 balanceou assim) e o Ra-Seru; cheio de HP e MP, sem AP e sem condições
	Member->LearnedArts = UJRPGArtSequenceLibrary::HeroArts(Key, false);
	Member->RaSeruLevel = FMath::Max(RaSeruLevel, 0);
	Member->Conditions.Empty();
	Member->AP = 0;
	Member->HP = Member->MaxHP;
	Member->MP = Member->MaxMP;
	Party->NotifyMemberChanged();

	UE_LOG(LogTemp, Log, TEXT("MuscleDome: %s no level %d, +%d%% (HP %d, ATK %d, UDF %d, LDF %d, SPD %d), %d Arts."),
		*Key.ToString(), Member->Level, Bonus, Member->MaxHP, Member->ATK, Member->UDF, Member->LDF, Member->SPD, Member->LearnedArts.Num());
	return true;
}

void AJRPGMuscleDome::StartFight()
{
	AJRPGBattleWaves* W = GetWaves();
	const UGameInstance* GI = GetGameInstance();
	const UPartySubsystem* Party = GI ? GI->GetSubsystem<UPartySubsystem>() : nullptr;
	FJRPGPartyMember Member;
	HPBeforeFight = Party && Party->GetMember(Fighter, Member) ? Member.HP : 0;
	// O relógio do jogo (sem pausa nem dilatação): um speedhack acelera o jogo e este relógio junto, então a luta conta
	// o mesmo tempo de jogo; ver MUSCLE_DOME.md, "Cheats"
	FightStartTime = GetWorld()->GetRealTimeSeconds();
	// Sem MenuCamera, a vista de agora (a parede) é a que volta depois da luta
	if (!MenuCamera)
	{
		const APlayerController* PC = UGameplayStatics::GetPlayerController(this, 0);
		ViewBeforeFight = PC ? PC->GetViewTarget() : nullptr;
	}
	// A luta usa a UI na tela (o HUD da batalha); ela volta para a parede quando a cena da luta sai (HandleFieldShown)
	SetUIOnWall(false);
	bFieldBack = false;
	if (W && W->StartWave(Round - 1))
	{
		Phase = EPhase::Fighting;
		return;
	}
	SetUIOnWall(true);
	// A luta não começou: a corrida termina como derrota (nada vai para o ranking)
	UE_LOG(LogTemp, Error, TEXT("MuscleDome: a luta do round %d não começou."), Round);
	Phase = EPhase::Result;
	bCleared = false;
	ShowScreen(TEXT("gameOver()"));
}

void AJRPGMuscleDome::HandleFieldShown()
{
	// Só as lutas do dome: fora de uma corrida a vista é de quem a pôs
	if (bRunActive)
	{
		ReturnToMenuCamera();
		SetUIOnWall(true);
		bFieldBack = true;
		// A contagem da luta que acabou abre já, com a câmera na parede (não espera o AfterFightDelay)
		if (GetWorldTimerManager().IsTimerActive(FightTimer))
		{
			GetWorldTimerManager().ClearTimer(FightTimer);
			ShowScreen(PendingTallyJS);
		}
	}
}

void AJRPGMuscleDome::SetUIOnWall(bool bOnWall)
{
	if (!WallScreen)
	{
		bOnWall = false;
	}
	if (bOnWall == bUIOnWall)
	{
		return;
	}
	bUIOnWall = bOnWall;
	const UGameInstance* GI = GetGameInstance();
	if (UWebUISubsystem* WebUI = GI ? GI->GetSubsystem<UWebUISubsystem>() : nullptr)
	{
		WebUI->SetUIOnWorldSurface(bOnWall);
		if (!bOnWall && WebUI->GetUITexture())
		{
			WebUI->ExecuteJS(TEXT("if (window.JRPGMuscleDome) { JRPGMuscleDome.wall(false); }"));
		}
	}
	if (WallScreen)
	{
		WallScreen->SetActorHiddenInGame(!bOnWall);
	}
	if (bOnWall)
	{
		RefreshWall();
		GetWorldTimerManager().SetTimer(WallTimer, this, &AJRPGMuscleDome::RefreshWall, 0.25f, true);
	}
	else
	{
		GetWorldTimerManager().ClearTimer(WallTimer);
	}
}

void AJRPGMuscleDome::RefreshWall()
{
	if (!WallScreen || !bUIOnWall)
	{
		return;
	}
	if (!WallMID)
	{
		UMaterialInterface* Base = WallMaterial.LoadSynchronous();
		UMeshComponent* Mesh = WallScreen->FindComponentByClass<UMeshComponent>();
		if (!Base || !Mesh)
		{
			if (!bWallWarned)
			{
				bWallWarned = true;
				UE_LOG(LogTemp, Warning, TEXT("MuscleDome: a UI na parede precisa de um WallScreen com malha e de um WallMaterial (%s)."),
					*WallMaterial.ToString());
			}
			return;
		}
		WallMID = UMaterialInstanceDynamic::Create(Base, this);
		for (int32 i = 0; i < FMath::Max(1, Mesh->GetNumMaterials()); ++i)
		{
			Mesh->SetMaterial(i, WallMID);
		}
	}
	const UGameInstance* GI = GetGameInstance();
	UWebUISubsystem* WebUI = GI ? GI->GetSubsystem<UWebUISubsystem>() : nullptr;
	UTexture2D* Tex = WebUI ? WebUI->GetUITexture() : nullptr;
	if (!Tex)
	{
		return;   // o shell ainda não desenhou o primeiro quadro
	}
	// O shell pode ter sido criado depois de a parede ligar: reaplicar é de graça (o widget ignora se já está assim)
	WebUI->SetUIOnWorldSurface(true);
	WallMID->SetTextureParameterValue(TEXT("UITexture"), Tex);
	WallMID->SetScalarParameterValue(TEXT("SourceAspect"), (float)Tex->GetSizeX() / FMath::Max(1, Tex->GetSizeY()));
	WallMID->SetScalarParameterValue(TEXT("TargetAspect"), WallAspect);
	// A cada vez: o documento do shell pode ainda não ter o JRPGMuscleDome (ou ter sido recarregado); no JS, repetir é
	// de graça
	WebUI->ExecuteJS(FString::Printf(TEXT("if (window.JRPGMuscleDome) { JRPGMuscleDome.wall(true, %s); }"),
		*FString::SanitizeFloat(WallAspect)));
}

void AJRPGMuscleDome::ReturnToMenuCamera()
{
	AActor* Target = MenuCamera ? MenuCamera.Get() : ViewBeforeFight.Get();
	APlayerController* PC = UGameplayStatics::GetPlayerController(this, 0);
	if (!PC || !Target)
	{
		return;
	}
	// Corte seco: a tela ainda está preta, e um blend pendente da arena (rumo ao personagem) é substituído por este
	PC->SetViewTargetWithBlend(Target, 0.0f);
}

void AJRPGMuscleDome::HandleBattleEnded(EJRPGBattleResult Result)
{
	if (Phase != EPhase::Fighting)
	{
		return; // uma luta que não é nossa
	}

	UGameInstance* GI = GetGameInstance();
	UPartySubsystem* Party = GI ? GI->GetSubsystem<UPartySubsystem>() : nullptr;
	const UBattleSubsystem* Battle = GI ? GI->GetSubsystem<UBattleSubsystem>() : nullptr;
	FJRPGPartyMember Member;
	const bool bWon = Result == EJRPGBattleResult::Victory && Party && Party->GetMember(Fighter, Member) && !Member.IsDead();

	if (bWon)
	{
		// A contagem do original (FUN_801D1184): três linhas de HP em % do máximo; os pontos são os nossos (ScoreRound)
		const int32 MaxHP = Member.MaxHP;
		const int32 Turns = Battle ? Battle->GetState().Round : 1;
		const int32 RowRound = Round * 2 * MaxHP / 100;
		const int32 RowTurns = FMath::Min(Turns, 8) * MaxHP / 100;
		const int32 RowOutcome = OutcomePercent * MaxHP / 100;
		const int32 RoundPoints = ScoreRound(Turns, Member.HP, MaxHP, FMath::Max(HPBeforeFight - Member.HP, 0));
		RunFightSeconds += FMath::Max(GetWorld()->GetRealTimeSeconds() - FightStartTime, 0.0);
		RunMaxHit = FMath::Max(RunMaxHit, BestComboThisFight());
		Total += RoundPoints;
		LastFightHP = Member.HP;
		LastFightMaxHP = MaxHP;
		Party->HealHP(Fighter, RowRound + RowTurns + RowOutcome);

		PendingTallyJS = FString::Printf(TEXT("tally({round:%d,hp:%d,hpMax:%d,rows:{round:%d,turns:%d,outcome:%d},points:%d,total:%d})"),
			Round, Member.HP, MaxHP, RowRound, RowTurns, RowOutcome, RoundPoints, Total);
		Phase = EPhase::Tally;
	}
	else
	{
		// Derrota, fuga ou luta abortada: game over (nada vai para o ranking)
		PendingTallyJS = TEXT("gameOver()");
		Phase = EPhase::Result;
		bCleared = false;
	}
	// Abre quando a câmera volta para a parede (HandleFieldShown); o timer é a reserva se esse aviso não chegar.
	// Se a cena já saiu antes do fim da luta, abre no próximo tick
	GetWorldTimerManager().SetTimer(FightTimer, FTimerDelegate::CreateWeakLambda(this, [this]() { ShowScreen(PendingTallyJS); }),
		bFieldBack ? 0.01f : FMath::Max(AfterFightDelay, 0.01f), false);
}

void AJRPGMuscleDome::NextRoundOrClear()
{
	if (Round < Rounds)
	{
		++Round;
		Phase = EPhase::RoundCard;
		ShowScreen(FString::Printf(TEXT("roundCard(%d)"), Round));
		return;
	}
	// O bônus do fim: o HP que sobrou depois da última luta (antes da recuperação do round)
	if (LastFightMaxHP > 0)
	{
		const int64 Bonus = static_cast<int64>(ClearBonus) * Courses[CourseIndex].ScoreMultiplier
			* FMath::Clamp(LastFightHP, 0, LastFightMaxHP) / LastFightMaxHP;
		Total = static_cast<int32>(FMath::Min<int64>(static_cast<int64>(Total) + Bonus, MAX_int32));
	}
	Phase = EPhase::Result;
	bCleared = true;
	RecordRank();
	ShowScreen(FString::Printf(TEXT("courseClear({total:%d})"), Total));
}

void AJRPGMuscleDome::EndRun()
{
	UGameInstance* GI = GetGameInstance();
	if (UPartySubsystem* Party = GI ? GI->GetSubsystem<UPartySubsystem>() : nullptr)
	{
		Party->LoadPartyState(SavedRoster);
	}
	if (UCoreSubsystem* Core = GI ? GI->GetSubsystem<UCoreSubsystem>() : nullptr)
	{
		Core->SetMaxLevel(SavedMaxLevel);
		for (const TPair<FName, int32>& Cap : SavedStatCaps)
		{
			Core->SetStatCap(Cap.Key, Cap.Value);
		}
	}
	SavedRoster.Reset();
	SavedStatCaps.Reset();
	bRunActive = false;
	CourseIndex = -1;
	Fighter = NAME_None;
	Round = 0;
}

// ---------------------------------------------------------------------------------------------
// Telas
// ---------------------------------------------------------------------------------------------

void AJRPGMuscleDome::ShowScreen(const FString& JSCall)
{
	PendingScreenJS = JSCall;
	ScreenRetries = 0;
	GetWorldTimerManager().ClearTimer(ScreenTimer);
	RetryScreen();
}

void AJRPGMuscleDome::RetryScreen()
{
	const UGameInstance* GI = GetGameInstance();
	UWebUISubsystem* WebUI = GI ? GI->GetSubsystem<UWebUISubsystem>() : nullptr;
	if (WebUI)
	{
		const EJRPGUIState State = WebUI->GetUIState();
		if ((State == EJRPGUIState::HudOnly || State == EJRPGUIState::MuscleDomeOpen) && WebUI->CallMuscleDome(PendingScreenJS))
		{
			PendingScreenJS.Reset();
			return;
		}
	}
	if (++ScreenRetries > MaxScreenRetries)
	{
		UE_LOG(LogTemp, Error, TEXT("MuscleDome: a UI não abriu para '%s' (estado da UI preso?)."), *PendingScreenJS);
		return;
	}
	GetWorldTimerManager().SetTimer(ScreenTimer, this, &AJRPGMuscleDome::RetryScreen, 0.25f, false);
}

FString AJRPGMuscleDome::BuildOpenPayloadJS(bool bWithIntro) const
{
	// Um lutador → valor, no formato {vahn:44,noa:43,gala:41}
	auto PerFighter = [this](const TMap<FName, int32>& Map)
	{
		TArray<FString> Parts;
		for (const FName& Key : Fighters)
		{
			Parts.Add(FString::Printf(TEXT("%s:%d"), *JRPGWebUI::ToJSStringLiteral(Lower(Key)), Map.FindRef(Key)));
		}
		return FString::Printf(TEXT("{%s}"), *FString::Join(Parts, TEXT(",")));
	};

	TArray<FString> CourseParts;
	for (const FJRPGMuscleDomeCourse& Course : Courses)
	{
		FString Entry = FString::Printf(TEXT("{key:%s,rounds:%d,stars:%d,kind:%s"),
			*JRPGWebUI::ToJSStringLiteral(Lower(Course.Key)), CountRounds(Course), Course.Stars,
			*JRPGWebUI::ToJSStringLiteral(CourseKindToJS(Course.Kind)));
		if (Course.Levels.Num() > 0)
		{
			Entry += TEXT(",level:") + PerFighter(Course.Levels);
		}
		bool bHasBonus = false;
		for (const TPair<FName, int32>& Pair : Course.Bonus)
		{
			bHasBonus |= Pair.Value > 0;
		}
		if (bHasBonus)
		{
			Entry += TEXT(",bonus:") + PerFighter(Course.Bonus);
		}
		CourseParts.Add(Entry + TEXT("}"));
	}

	TArray<FString> FighterParts;
	for (const FName& Key : Fighters)
	{
		FighterParts.Add(FString::Printf(TEXT("{key:%s}"), *JRPGWebUI::ToJSStringLiteral(Lower(Key))));
	}

	FString Payload = FString::Printf(TEXT("{courses:[%s],fighters:[%s],ranks:%s,intro:%s"), *FString::Join(CourseParts, TEXT(",")),
		*FString::Join(FighterParts, TEXT(",")), *BuildRanksJS(), bWithIntro ? TEXT("true") : TEXT("false"));
	if (Save && !Save->Language.IsEmpty())
	{
		Payload += TEXT(",lang:") + JRPGWebUI::ToJSStringLiteral(Save->Language);
	}
	return Payload + TEXT("}");
}

FString AJRPGMuscleDome::BuildRanksJS() const
{
	TArray<FString> Parts;
	for (const FJRPGMuscleDomeRank& Rank : GetRanks())
	{
		Parts.Add(FString::Printf(TEXT("{course:%s,fighter:%s,points:%d,time:%d,hits:%d}"), *JRPGWebUI::ToJSStringLiteral(Lower(Rank.Course)),
			*JRPGWebUI::ToJSStringLiteral(Lower(Rank.Fighter)), Rank.Points, Rank.TimeMs, Rank.MaxHit));
	}
	return FString::Printf(TEXT("[%s]"), *FString::Join(Parts, TEXT(",")));
}

int32 AJRPGMuscleDome::CountRounds(const FJRPGMuscleDomeCourse& Course) const
{
	if (Course.WavesFile.IsEmpty())
	{
		return FMath::Max(Course.RoundsWithoutWaves, 1);
	}
	// Só conta as ondas do arquivo (a corrida carrega de verdade no 'start')
	FString Json;
	TSharedPtr<FJsonObject> Root;
	const TArray<TSharedPtr<FJsonValue>>* WaveValues = nullptr;
	if (FFileHelper::LoadFileToString(Json, *AJRPGBattleWaves::ResolveWavesFilePath(Course.WavesFile))
		&& FJsonSerializer::Deserialize(TJsonReaderFactory<>::Create(Json), Root) && Root.IsValid()
		&& Root->TryGetArrayField(TEXT("waves"), WaveValues))
	{
		return WaveValues->Num();
	}
	UE_LOG(LogTemp, Warning, TEXT("MuscleDome: não li as ondas de '%s' (%s)."), *Course.Key.ToString(), *Course.WavesFile);
	// Sem o arquivo: o par mais longo diz quantos rounds o curso tem
	int32 Longest = 1;
	for (const TPair<FName, FJRPGMuscleDomePar>& FighterPar : Course.Par)
	{
		Longest = FMath::Max(Longest, FighterPar.Value.Turns.Num());
	}
	return Longest;
}

// ---------------------------------------------------------------------------------------------
// Save e ranking
// ---------------------------------------------------------------------------------------------

// Uma cadeia tem no máximo 16 comandos e uma Art soma alguns golpes: acima disto não sai de uma luta de verdade
static constexpr int32 MaxPlausibleHit = 64;

void AJRPGMuscleDome::LoadSave()
{
	Save = UJRPGMuscleDomeSave::LoadOrCreate();
	if (!Save)
	{
		return;
	}
	// Fica só o que passa em tudo: assinatura, curso e lutador conhecidos, pontos possíveis, sem cópias da mesma corrida
	TSet<FGuid> Seen;
	const int32 Dropped = Save->Ranks.RemoveAll([this, &Seen](const FJRPGMuscleDomeRank& Rank)
	{
		const FJRPGMuscleDomeCourse* Course = FindCourse(Rank.Course);
		const bool bValid = Course && Course->Kind != EJRPGMuscleDomeCourseKind::Custom && IsKnownFighter(Rank.Fighter)
			&& Rank.Points > 0 && Rank.Points <= GetCourseMaxPoints(Rank.Course) && Rank.Id.IsValid() && !Seen.Contains(Rank.Id)
			&& Rank.TimeMs >= 0 && Rank.MaxHit >= 0 && Rank.MaxHit <= MaxPlausibleHit
			&& UJRPGMuscleDomeSave::IsSigned(Rank, RankingSecret);
		if (bValid)
		{
			Seen.Add(Rank.Id);
		}
		return !bValid;
	});
	if (Dropped > 0)
	{
		UE_LOG(LogTemp, Warning, TEXT("MuscleDome: %d entrada(s) do ranking descartada(s) — assinatura inválida, pontos impossíveis ou cópia."), Dropped);
		Save->Write();
	}
}

void AJRPGMuscleDome::RecordRank()
{
	if (!Save || Total <= 0 || !Courses.IsValidIndex(CourseIndex))
	{
		return;
	}
	const FName CourseKey = Courses[CourseIndex].Key;
	FJRPGMuscleDomeRank Rank;
	Rank.Course = CourseKey;
	Rank.Fighter = Fighter;
	Rank.Points = Total;
	Rank.TimeMs = static_cast<int32>(FMath::Min(RunFightSeconds * 1000.0, static_cast<double>(MAX_int32)));
	Rank.MaxHit = RunMaxHit;
	Rank.Date = FDateTime::UtcNow();
	Rank.Id = FGuid::NewGuid();
	Rank.Signature = UJRPGMuscleDomeSave::Sign(Rank, RankingSecret);
	Save->Ranks.Add(Rank);

	// Só as MaxRanksPerCourse melhores deste curso ficam
	TArray<int32> OfCourse;
	for (int32 i = 0; i < Save->Ranks.Num(); ++i)
	{
		if (Save->Ranks[i].Course == CourseKey)
		{
			OfCourse.Add(i);
		}
	}
	if (OfCourse.Num() > MaxRanksPerCourse)
	{
		// A ordem do quadro: mais pontos; empate, menos tempo; empate, a mais antiga
		OfCourse.Sort([this](int32 A, int32 B)
		{
			const FJRPGMuscleDomeRank& RA = Save->Ranks[A];
			const FJRPGMuscleDomeRank& RB = Save->Ranks[B];
			if (RA.Points != RB.Points) return RA.Points > RB.Points;
			if (RA.TimeMs != RB.TimeMs) return (RA.TimeMs > 0 ? RA.TimeMs : MAX_int32) < (RB.TimeMs > 0 ? RB.TimeMs : MAX_int32);
			return RA.Date < RB.Date;
		});
		TArray<int32> Drop(OfCourse.GetData() + MaxRanksPerCourse, OfCourse.Num() - MaxRanksPerCourse);
		Drop.Sort([](int32 A, int32 B) { return A > B; });
		for (const int32 Index : Drop)
		{
			Save->Ranks.RemoveAt(Index);
		}
	}
	Save->Write();
	UE_LOG(LogTemp, Log, TEXT("MuscleDome: %s com %s, %d pontos — no ranking."), *CourseKey.ToString(), *Fighter.ToString(), Total);
}

void AJRPGMuscleDome::SaveLanguage(const FString& Code)
{
	// Um código curto de idioma ('en', 'pt', 'pt-br'): nada mais entra no save
	bool bValid = Code.Len() >= 2 && Code.Len() <= 8;
	for (const TCHAR C : Code)
	{
		bValid &= FChar::IsAlpha(C) || C == TEXT('-') || C == TEXT('_');
	}
	if (!bValid || !Save)
	{
		UE_LOG(LogTemp, Warning, TEXT("MuscleDome: idioma '%s' recusado."), *Code);
		return;
	}
	if (Save->Language != Code)
	{
		Save->Language = Code;
		Save->Write();
	}
}

TArray<FJRPGMuscleDomeRank> AJRPGMuscleDome::GetRanks() const
{
	return Save ? Save->Ranks : TArray<FJRPGMuscleDomeRank>();
}

int32 AJRPGMuscleDome::GetCourseMaxPoints(FName CourseKey) const
{
	const FJRPGMuscleDomeCourse* Course = FindCourse(CourseKey);
	if (!Course || Course->Kind == EJRPGMuscleDomeCourseKind::Custom)
	{
		return 0;
	}
	// Cada round com todos os bônus no máximo, mais o bônus do fim com o HP cheio
	const int64 Top = 100 + SpeedBonus + HealthBonus + PerfectBonus + FMath::Max3(HyperBonus, SuperBonus, MiracleBonus) + HitBonus;
	int64 Sum = static_cast<int64>(ClearBonus) * Course->ScoreMultiplier;
	for (int32 R = 1, CourseRounds = CountRounds(*Course); R <= CourseRounds; ++R)
	{
		Sum += static_cast<int64>(RoundBase) * R * Course->ScoreMultiplier * Top / 100;
	}
	return static_cast<int32>(FMath::Min<int64>(Sum, MAX_int32));
}

int32 AJRPGMuscleDome::ScoreRound(int32 Turns, int32 HP, int32 MaxHP, int32 Taken) const
{
	const FJRPGMuscleDomeCourse& Course = Courses[CourseIndex];
	const FJRPGMuscleDomePar* FighterPar = Course.Par.Find(Fighter);
	const int32 Par = FighterPar && FighterPar->Turns.IsValidIndex(Round - 1) ? FMath::Max(FighterPar->Turns[Round - 1], 1) : 1;
	const int64 Base = static_cast<int64>(RoundBase) * Round * Course.ScoreMultiplier;
	const int32 Speed = FMath::Clamp(SpeedBonus * (2 * Par - Turns) / (2 * Par), 0, SpeedBonus);
	const int32 Health = MaxHP > 0 ? HealthBonus * FMath::Clamp(HP, 0, MaxHP) / MaxHP : 0;
	const int32 Perfect = Taken <= 0 ? PerfectBonus : 0;
	const int32 Style = StyleBonusThisFight();
	const int32* CapPtr = HitCap.Find(Fighter);
	const int32 Cap = FMath::Max(CapPtr ? *CapPtr : 14, 1);
	const int32 Combo = BestComboThisFight();
	const int32 Hits = HitBonus * FMath::Min(Combo, Cap) / Cap;
	UE_LOG(LogTemp, Log, TEXT("MuscleDome: round %d — %d turnos (par %d) +%d%%, HP +%d%%, sem dano +%d%%, estilo +%d%%, %d hits +%d%%."),
		Round, Turns, Par, Speed, Health, Perfect, Style, Combo, Hits);
	return static_cast<int32>(FMath::Min<int64>(Base * (100 + Speed + Health + Perfect + Style + Hits) / 100, MAX_int32));
}

int32 AJRPGMuscleDome::BestComboThisFight() const
{
	const UGameInstance* GI = GetGameInstance();
	const UBattleSubsystem* Battle = GI ? GI->GetSubsystem<UBattleSubsystem>() : nullptr;
	if (!Battle)
	{
		return 0;
	}
	// ComboTotal: um por alvo no fim de cada ação; num alvo inimigo, a combo é do lutador (ele luta sozinho)
	int32 Best = 0;
	const TArray<FJRPGCombatant>& Combatants = Battle->GetCombatants();
	for (const FJRPGBattleEvent& Event : Battle->GetEventLog())
	{
		if (Event.Type == EJRPGBattleEventType::ComboTotal && Combatants.IsValidIndex(Event.SlotIndex)
			&& Combatants[Event.SlotIndex].Side == EJRPGBattleSide::Enemy)
		{
			Best = FMath::Max(Best, Event.Count);
		}
	}
	return Best;
}

int32 AJRPGMuscleDome::StyleBonusThisFight() const
{
	const UGameInstance* GI = GetGameInstance();
	const UBattleSubsystem* Battle = GI ? GI->GetSubsystem<UBattleSubsystem>() : nullptr;
	const UDataTable* ArtsTable = UCoreSubsystem::ResolveDataTable(TEXT("DT_Arts"));
	if (!Battle || !ArtsTable)
	{
		return 0;
	}
	// A maior especial que o lado da party chegou a fazer (ArtRecognized), pelo Kind no DT_Arts
	int32 Best = 0;
	const TArray<FJRPGCombatant>& Combatants = Battle->GetCombatants();
	for (const FJRPGBattleEvent& Event : Battle->GetEventLog())
	{
		if (Event.Type != EJRPGBattleEventType::ArtRecognized || !Combatants.IsValidIndex(Event.SlotIndex)
			|| Combatants[Event.SlotIndex].Side != EJRPGBattleSide::Party)
		{
			continue;
		}
		if (const FJRPGArtData* Art = ArtsTable->FindRow<FJRPGArtData>(Event.ArtKey, TEXT("MuscleDomeScore"), false))
		{
			switch (Art->Kind)
			{
			case EJRPGArtKind::Hyper:   Best = FMath::Max(Best, HyperBonus);   break;
			case EJRPGArtKind::Super:   Best = FMath::Max(Best, SuperBonus);   break;
			case EJRPGArtKind::Miracle: Best = FMath::Max(Best, MiracleBonus); break;
			default: break;
			}
		}
	}
	return Best;
}

AJRPGBattleWaves* AJRPGMuscleDome::GetWaves() const
{
	return Waves ? Waves.Get() : OwnWaves.Get();
}

const FJRPGMuscleDomeCourse* AJRPGMuscleDome::FindCourse(FName Key) const
{
	return Courses.FindByPredicate([Key](const FJRPGMuscleDomeCourse& Course) { return Course.Key == Key; });
}

bool AJRPGMuscleDome::IsKnownFighter(FName Key) const
{
	return Fighters.Contains(Key);
}
