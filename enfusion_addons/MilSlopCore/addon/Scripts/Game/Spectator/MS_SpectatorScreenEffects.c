// Native injury effects share the active camera and otherwise keep updating
// from the spectator's previous body after the player camera is replaced.
modded class SCR_BaseScreenEffect
{
	void MS_SetSpectatorView(bool spectating, IEntity character)
	{
		if (spectating)
		{
			DisplayOnSuspended();
			ClearEffects();
		}
		else
		{
			DisplayControlledEntityChanged(null, character);
			DisplayOnResumed();
		}
	}
}

modded class SCR_ScreenEffectsManager
{
	protected bool m_bMS_Spectating;

	void MS_SetSpectatorView(bool spectating)
	{
		if (!spectating && !m_bMS_Spectating)
			return;
		array<BaseInfoDisplay> displays = {};
		GetInfoDisplays(displays);
		foreach (BaseInfoDisplay display : displays)
		{
			SCR_BaseScreenEffect effect = SCR_BaseScreenEffect.Cast(display);
			if (effect)
				effect.MS_SetSpectatorView(spectating, GetGame().GetPlayerController().GetControlledEntity());
		}
		m_bMS_Spectating = spectating;
		if (!spectating)
			SettingsChanged();
	}

	override void DisplayUpdate(IEntity owner, float timeSlice)
	{
		MS_SpectatorComponent spectator = MS_SpectatorComponent.GetInstance();
		bool spectating = spectator && spectator.HasLocalView();
		MS_SetSpectatorView(spectating);
		if (spectating)
		{
			m_wRoot.SetVisible(false);
			return;
		}
		super.DisplayUpdate(owner, timeSlice);
	}
}
