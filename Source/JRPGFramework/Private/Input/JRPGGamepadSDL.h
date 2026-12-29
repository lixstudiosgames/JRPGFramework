#pragma once

/**
 * Controles que não são XInput (DualShock 4, DualSense, Switch Pro, genéricos), lidos pelo SDL3.
 *
 * No Windows a engine só lê XInput: um controle da Sony aparece no Windows e o jogo não recebe nada.
 * Aqui eles viram as mesmas teclas Gamepad_* do XInput, então menu, campo e luta não sabem a diferença.
 *
 * Com um controle XInput ligado (inclusive o virtual do Steam ou do DS4Windows) este caminho se cala:
 * o mesmo controle físico chegaria duas vezes.
 *
 * Sem a Content/ThirdParty/SDL3/SDL3.dll o jogo segue só com XInput.
 */
namespace JRPGGamepadSDL
{
	/** Registra o dispositivo na engine; o SDL só é carregado quando ela for ler os controles. */
	void Register();
	void Unregister();
}
