#include "Input/JRPGGamepadSDL.h"

#include "CoreMinimal.h"
#include "Features/IModularFeatures.h"
#include "GenericPlatform/GenericApplicationMessageHandler.h"
#include "GenericPlatform/GenericPlatformInputDeviceMapper.h"
#include "HAL/PlatformProcess.h"
#include "HAL/PlatformTime.h"
#include "IInputDevice.h"
#include "IInputDeviceModule.h"
#include "Interfaces/IPluginManager.h"
#include "Misc/ConfigCacheIni.h"
#include "Misc/Paths.h"

DEFINE_LOG_CATEGORY_STATIC(LogJRPGGamepad, Log, All);

namespace
{
	/**
	 * As funções do SDL3 usadas aqui, buscadas na DLL em tempo de execução: sem .lib nem headers no repo, e
	 * sem a DLL o jogo ainda abre. A ABI do SDL3 é estável; os números abaixo são os dos enums dele.
	 */
	struct FSDL
	{
		using FGamepad = void;

		bool        (*Init)(uint32 Flags) = nullptr;
		void        (*Quit)() = nullptr;
		bool        (*SetHint)(const char* Name, const char* Value) = nullptr;
		const char* (*GetError)() = nullptr;
		void        (*Free)(void* Mem) = nullptr;
		void        (*FlushEvents)(uint32 Min, uint32 Max) = nullptr;
		void        (*UpdateGamepads)() = nullptr;
		uint32*     (*GetGamepads)(int* Count) = nullptr;
		int         (*GetGamepadTypeForID)(uint32 Id) = nullptr;
		const char* (*GetGamepadPathForID)(uint32 Id) = nullptr;
		const char* (*GetGamepadNameForID)(uint32 Id) = nullptr;
		FGamepad*   (*OpenGamepad)(uint32 Id) = nullptr;
		void        (*CloseGamepad)(FGamepad* Pad) = nullptr;
		bool        (*GetGamepadButton)(FGamepad* Pad, int Button) = nullptr;
		int16       (*GetGamepadAxis)(FGamepad* Pad, int Axis) = nullptr;

		void* Dll = nullptr;

		bool Load()
		{
			const TSharedPtr<IPlugin> Plugin = IPluginManager::Get().FindPlugin(TEXT("JRPGFramework"));
			if (!Plugin.IsValid())
			{
				return false;
			}
			const FString Path = FPaths::ConvertRelativePathToFull(Plugin->GetBaseDir() / TEXT("Content/ThirdParty/SDL3/SDL3.dll"));
			Dll = FPaths::FileExists(Path) ? FPlatformProcess::GetDllHandle(*Path) : nullptr;
			if (!Dll)
			{
				UE_LOG(LogJRPGGamepad, Warning, TEXT("SDL3.dll nao carregou de '%s': so controles XInput vao funcionar."), *Path);
				return false;
			}

			bool bOk = true;
			auto Bind = [this, &bOk](auto& Function, const TCHAR* Name)
			{
				Function = reinterpret_cast<std::decay_t<decltype(Function)>>(FPlatformProcess::GetDllExport(Dll, Name));
				bOk &= Function != nullptr;
			};
			Bind(Init, TEXT("SDL_Init"));
			Bind(Quit, TEXT("SDL_Quit"));
			Bind(SetHint, TEXT("SDL_SetHint"));
			Bind(GetError, TEXT("SDL_GetError"));
			Bind(Free, TEXT("SDL_free"));
			Bind(FlushEvents, TEXT("SDL_FlushEvents"));
			Bind(UpdateGamepads, TEXT("SDL_UpdateGamepads"));
			Bind(GetGamepads, TEXT("SDL_GetGamepads"));
			Bind(GetGamepadTypeForID, TEXT("SDL_GetGamepadTypeForID"));
			Bind(GetGamepadPathForID, TEXT("SDL_GetGamepadPathForID"));
			Bind(GetGamepadNameForID, TEXT("SDL_GetGamepadNameForID"));
			Bind(OpenGamepad, TEXT("SDL_OpenGamepad"));
			Bind(CloseGamepad, TEXT("SDL_CloseGamepad"));
			Bind(GetGamepadButton, TEXT("SDL_GetGamepadButton"));
			Bind(GetGamepadAxis, TEXT("SDL_GetGamepadAxis"));
			if (!bOk)
			{
				UE_LOG(LogJRPGGamepad, Warning, TEXT("SDL3.dll sem alguma das funcoes esperadas: so controles XInput vao funcionar."));
				return false;
			}

			// O padrão ("1") põe o DualShock num modo que o tira dos programas em DirectInput até religar o controle;
			// "auto" só faz isso para quem usa vibração ou giroscópio, e aqui ninguém usa.
			SetHint("SDL_JOYSTICK_ENHANCED_REPORTS", "auto");
			// O Ctrl+C e afins são da engine
			SetHint("SDL_NO_SIGNAL_HANDLERS", "1");

			constexpr uint32 InitGamepad = 0x00002000;
			if (!Init(InitGamepad))
			{
				UE_LOG(LogJRPGGamepad, Warning, TEXT("SDL3 nao iniciou (%s): so controles XInput vao funcionar."), UTF8_TO_TCHAR(GetError()));
				return false;
			}
			bInitialized = true;
			return true;
		}

		~FSDL()
		{
			if (bInitialized)
			{
				Quit();
			}
			if (Dll)
			{
				FPlatformProcess::FreeDllHandle(Dll);
			}
		}

	private:
		bool bInitialized = false;
	};

	// SDL_GamepadAxis
	enum { AxisLeftX, AxisLeftY, AxisRightX, AxisRightY, AxisLeftTrigger, AxisRightTrigger, NumAxes };

	// SDL_GamepadButton → tecla da engine. Por posição, não por letra: "South" é o X da Sony e o B da Nintendo.
	struct FButtonMap { int Button; FGamepadKeyNames::Type Key; };
	const TArray<FButtonMap>& ButtonMap()
	{
		static const TArray<FButtonMap> Map = {
			{ 0,  FGamepadKeyNames::FaceButtonBottom },
			{ 1,  FGamepadKeyNames::FaceButtonRight },
			{ 2,  FGamepadKeyNames::FaceButtonLeft },
			{ 3,  FGamepadKeyNames::FaceButtonTop },
			{ 4,  FGamepadKeyNames::SpecialLeft },
			{ 6,  FGamepadKeyNames::SpecialRight },
			{ 7,  FGamepadKeyNames::LeftThumb },
			{ 8,  FGamepadKeyNames::RightThumb },
			{ 9,  FGamepadKeyNames::LeftShoulder },
			{ 10, FGamepadKeyNames::RightShoulder },
			{ 11, FGamepadKeyNames::DPadUp },
			{ 12, FGamepadKeyNames::DPadDown },
			{ 13, FGamepadKeyNames::DPadLeft },
			{ 14, FGamepadKeyNames::DPadRight },
		};
		return Map;
	}

	// As mesmas zonas mortas do XInput, para os dois tipos de controle responderem igual
	constexpr float LeftDeadZone = 7849.f / 32767.f;
	constexpr float RightDeadZone = 8689.f / 32767.f;
	constexpr float TriggerThreshold = 30.f / 255.f;

	class FGamepadSDLDevice final : public IInputDevice
	{
	public:
		explicit FGamepadSDLDevice(const TSharedRef<FGenericApplicationMessageHandler>& InHandler)
			: Handler(InHandler)
		{
			GConfig->GetFloat(TEXT("/Script/Engine.InputSettings"), TEXT("InitialButtonRepeatDelay"), InitialRepeatDelay, GInputIni);
			GConfig->GetFloat(TEXT("/Script/Engine.InputSettings"), TEXT("ButtonRepeatDelay"), RepeatDelay, GInputIni);
		}

		virtual ~FGamepadSDLDevice() override
		{
			// Sem eventos de "soltou": no fechamento a engine já pode ter ido embora
			for (FPad& Pad : Pads)
			{
				SDL.CloseGamepad(Pad.Handle);
			}
		}

		bool Initialize() { return SDL.Load(); }

		virtual void Tick(float DeltaTime) override {}

		virtual void SendControllerEvents() override
		{
			SDL.UpdateGamepads();
			// Ninguém lê a fila de eventos do SDL; sem isto ela só cresce
			SDL.FlushEvents(0, 0xFFFF);

			const double Now = FPlatformTime::Seconds();
			if (Now >= NextScanTime)
			{
				NextScanTime = Now + 0.5;
				RefreshPads();
			}
			for (FPad& Pad : Pads)
			{
				SendPad(Pad, Now, false);
			}
		}

		virtual void SetMessageHandler(const TSharedRef<FGenericApplicationMessageHandler>& InHandler) override { Handler = InHandler; }
		virtual bool Exec(UWorld* InWorld, const TCHAR* Cmd, FOutputDevice& Ar) override { return false; }
		virtual void SetChannelValue(int32 ControllerId, FForceFeedbackChannelType ChannelType, float Value) override {}
		virtual void SetChannelValues(int32 ControllerId, const FForceFeedbackValues& Values) override {}
		virtual bool SupportsForceFeedback(int32 ControllerId) override { return false; }
		virtual bool IsGamepadAttached() const override { return Pads.Num() > 0; }

	private:
		struct FKeyState { bool bDown = false; double NextRepeat = 0.0; };

		struct FPad
		{
			uint32 Id = 0;
			FSDL::FGamepad* Handle = nullptr;
			FInputDeviceId DeviceId = INPUTDEVICEID_NONE;
			TMap<FName, FKeyState> Keys;
			float Axes[NumAxes] = {};
		};

		/** Abre os controles novos e fecha os que saíram (ou todos, se apareceu um XInput). */
		void RefreshPads()
		{
			int Count = 0;
			uint32* Ids = SDL.GetGamepads(&Count);
			TArray<uint32> Wanted;
			for (int i = 0; Ids && i < Count; ++i)
			{
				if (IsXInput(Ids[i]))
				{
					Wanted.Reset();
					break;
				}
				Wanted.Add(Ids[i]);
			}
			SDL.Free(Ids);

			for (int32 i = Pads.Num() - 1; i >= 0; --i)
			{
				if (!Wanted.Contains(Pads[i].Id))
				{
					ClosePad(Pads[i]);
					Pads.RemoveAt(i);
				}
			}
			for (const uint32 Id : Wanted)
			{
				if (!Pads.ContainsByPredicate([Id](const FPad& Pad) { return Pad.Id == Id; }))
				{
					OpenPad(Id);
				}
			}
		}

		bool IsXInput(uint32 Id) const
		{
			const int Type = SDL.GetGamepadTypeForID(Id);
			const char* Path = SDL.GetGamepadPathForID(Id);
			return Type == 2 /*XBOX360*/ || Type == 3 /*XBOXONE*/ || (Path && FCStringAnsi::Strncmp(Path, "XInput", 6) == 0);
		}

		void OpenPad(uint32 Id)
		{
			FSDL::FGamepad* Handle = SDL.OpenGamepad(Id);
			if (!Handle)
			{
				return; // outro programa pode estar com ele; tenta de novo na próxima busca
			}
			IPlatformInputDeviceMapper& Mapper = IPlatformInputDeviceMapper::Get();
			FPad& Pad = Pads.AddDefaulted_GetRef();
			Pad.Id = Id;
			Pad.Handle = Handle;
			Pad.DeviceId = Mapper.AllocateNewInputDeviceId();
			// Sempre o jogador principal: o jogo é de um só, e o segundo controle cairia num usuário que não existe
			Mapper.Internal_MapInputDeviceToUser(Pad.DeviceId, Mapper.GetPrimaryPlatformUser(), EInputDeviceConnectionState::Connected);
			UE_LOG(LogJRPGGamepad, Log, TEXT("Controle ligado: %s"), UTF8_TO_TCHAR(SDL.GetGamepadNameForID(Id)));
		}

		void ClosePad(FPad& Pad)
		{
			SendPad(Pad, FPlatformTime::Seconds(), true);
			SDL.CloseGamepad(Pad.Handle);
			IPlatformInputDeviceMapper& Mapper = IPlatformInputDeviceMapper::Get();
			Mapper.Internal_MapInputDeviceToUser(Pad.DeviceId, Mapper.GetUserForUnpairedInputDevices(), EInputDeviceConnectionState::Disconnected);
			UE_LOG(LogJRPGGamepad, Log, TEXT("Controle desligado"));
		}

		/** bRelease = manda tudo solto (o controle saiu com um botão apertado). */
		void SendPad(FPad& Pad, double Now, bool bRelease)
		{
			float Axes[NumAxes] = {};
			for (int Axis = 0; Axis < NumAxes && !bRelease; ++Axis)
			{
				Axes[Axis] = FMath::Clamp(SDL.GetGamepadAxis(Pad.Handle, Axis) / 32767.f, -1.f, 1.f);
			}
			// No SDL o eixo Y cresce para baixo; na engine, para cima
			Axes[AxisLeftY] = -Axes[AxisLeftY];
			Axes[AxisRightY] = -Axes[AxisRightY];

			SendAxis(Pad, AxisLeftX, FGamepadKeyNames::LeftAnalogX, Axes, LeftDeadZone);
			SendAxis(Pad, AxisLeftY, FGamepadKeyNames::LeftAnalogY, Axes, LeftDeadZone);
			SendAxis(Pad, AxisRightX, FGamepadKeyNames::RightAnalogX, Axes, RightDeadZone);
			SendAxis(Pad, AxisRightY, FGamepadKeyNames::RightAnalogY, Axes, RightDeadZone);
			SendAxis(Pad, AxisLeftTrigger, FGamepadKeyNames::LeftTriggerAnalog, Axes, TriggerThreshold);
			SendAxis(Pad, AxisRightTrigger, FGamepadKeyNames::RightTriggerAnalog, Axes, TriggerThreshold);

			for (const FButtonMap& Map : ButtonMap())
			{
				SendKey(Pad, Map.Key, !bRelease && SDL.GetGamepadButton(Pad.Handle, Map.Button), Now);
			}
			SendKey(Pad, FGamepadKeyNames::LeftTriggerThreshold, Axes[AxisLeftTrigger] > TriggerThreshold, Now);
			SendKey(Pad, FGamepadKeyNames::RightTriggerThreshold, Axes[AxisRightTrigger] > TriggerThreshold, Now);
			SendKey(Pad, FGamepadKeyNames::LeftStickUp, Axes[AxisLeftY] > LeftDeadZone, Now);
			SendKey(Pad, FGamepadKeyNames::LeftStickDown, Axes[AxisLeftY] < -LeftDeadZone, Now);
			SendKey(Pad, FGamepadKeyNames::LeftStickLeft, Axes[AxisLeftX] < -LeftDeadZone, Now);
			SendKey(Pad, FGamepadKeyNames::LeftStickRight, Axes[AxisLeftX] > LeftDeadZone, Now);
			SendKey(Pad, FGamepadKeyNames::RightStickUp, Axes[AxisRightY] > RightDeadZone, Now);
			SendKey(Pad, FGamepadKeyNames::RightStickDown, Axes[AxisRightY] < -RightDeadZone, Now);
			SendKey(Pad, FGamepadKeyNames::RightStickLeft, Axes[AxisRightX] < -RightDeadZone, Now);
			SendKey(Pad, FGamepadKeyNames::RightStickRight, Axes[AxisRightX] > RightDeadZone, Now);
		}

		void SendAxis(FPad& Pad, int Axis, const FGamepadKeyNames::Type& Key, const float (&Axes)[NumAxes], float DeadZone)
		{
			const float Value = Axes[Axis];
			if (Value != Pad.Axes[Axis] || FMath::Abs(Value) > DeadZone)
			{
				Pad.Axes[Axis] = Value;
				Handler->OnControllerAnalog(Key, IPlatformInputDeviceMapper::Get().GetPrimaryPlatformUser(), Pad.DeviceId, Value);
			}
		}

		void SendKey(FPad& Pad, const FGamepadKeyNames::Type& Key, bool bDown, double Now)
		{
			const FPlatformUserId User = IPlatformInputDeviceMapper::Get().GetPrimaryPlatformUser();
			FKeyState& State = Pad.Keys.FindOrAdd(Key);
			if (bDown != State.bDown)
			{
				State.bDown = bDown;
				State.NextRepeat = Now + InitialRepeatDelay;
				if (bDown)
				{
					Handler->OnControllerButtonPressed(Key, User, Pad.DeviceId, false);
				}
				else
				{
					Handler->OnControllerButtonReleased(Key, User, Pad.DeviceId, false);
				}
			}
			else if (bDown && Now >= State.NextRepeat)
			{
				State.NextRepeat = Now + RepeatDelay;
				Handler->OnControllerButtonPressed(Key, User, Pad.DeviceId, true);
			}
		}

		TSharedRef<FGenericApplicationMessageHandler> Handler;
		FSDL SDL;
		TArray<FPad> Pads;
		double NextScanTime = 0.0;
		float InitialRepeatDelay = 0.2f;
		float RepeatDelay = 0.1f;
	};

	/** A engine cria os dispositivos por esta interface; aqui ela é só o registro, não um módulo à parte. */
	class FGamepadSDLFactory final : public IInputDeviceModule
	{
	public:
		virtual TSharedPtr<IInputDevice> CreateInputDevice(const TSharedRef<FGenericApplicationMessageHandler>& InHandler) override
		{
			TSharedPtr<FGamepadSDLDevice> Device = MakeShared<FGamepadSDLDevice>(InHandler);
			return Device->Initialize() ? Device : nullptr;
		}
	};

	FGamepadSDLFactory GFactory;
}

void JRPGGamepadSDL::Register()
{
	IModularFeatures::Get().RegisterModularFeature(IInputDeviceModule::GetModularFeatureName(), &GFactory);
}

void JRPGGamepadSDL::Unregister()
{
	IModularFeatures::Get().UnregisterModularFeature(IInputDeviceModule::GetModularFeatureName(), &GFactory);
}
