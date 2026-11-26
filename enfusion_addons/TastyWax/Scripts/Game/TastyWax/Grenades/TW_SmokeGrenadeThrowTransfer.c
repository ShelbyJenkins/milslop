// Preserve per-item color if the stock grenade pipeline creates a distinct
// projectile entity. When the held grenade itself becomes the projectile this
// is intentionally a no-op.

modded class SCR_CharacterControllerComponent
{
	protected EventHandlerManagerComponent m_TWSmokeGrenadeEventHandler;
	protected bool m_bTWSmokeGrenadeColorRemembered;
	protected int m_iTWSmokeGrenadeRedQuantized = 30;
	protected int m_iTWSmokeGrenadeGreenQuantized;
	protected int m_iTWSmokeGrenadeBlueQuantized;

	override void OnInit(IEntity owner)
	{
		super.OnInit(owner);
		m_TWSmokeGrenadeEventHandler = EventHandlerManagerComponent.Cast(
			owner.FindComponent(EventHandlerManagerComponent)
		);
		if (m_TWSmokeGrenadeEventHandler)
		{
			m_TWSmokeGrenadeEventHandler.RegisterScriptHandler(
				"OnGrenadeThrown",
				this,
				TW_OnGrenadeThrown
			);
			m_TWSmokeGrenadeEventHandler.RegisterScriptHandler(
				"OnWeaponChanged",
				this,
				TW_OnWeaponChanged,
				true
			);
		}
	}

	override void OnDelete(IEntity owner)
	{
		if (m_TWSmokeGrenadeEventHandler)
		{
			m_TWSmokeGrenadeEventHandler.RemoveScriptHandler(
				"OnGrenadeThrown",
				this,
				TW_OnGrenadeThrown
			);
			m_TWSmokeGrenadeEventHandler.RemoveScriptHandler(
				"OnWeaponChanged",
				this,
				TW_OnWeaponChanged,
				true
			);
		}
		m_TWSmokeGrenadeEventHandler = null;
		super.OnDelete(owner);
	}

	void TW_RememberSmokeGrenadeColor(
		int redQuantized,
		int greenQuantized,
		int blueQuantized)
	{
		if (!Replication.IsServer()
			|| !TW_SmokeColorMath.IsQuantizedRGBValid(
				redQuantized,
				greenQuantized,
				blueQuantized
			))
		{
			return;
		}

		m_iTWSmokeGrenadeRedQuantized = redQuantized;
		m_iTWSmokeGrenadeGreenQuantized = greenQuantized;
		m_iTWSmokeGrenadeBlueQuantized = blueQuantized;
		m_bTWSmokeGrenadeColorRemembered = true;
	}

	protected void TW_OnWeaponChanged(
		BaseWeaponComponent weapon,
		BaseWeaponComponent previousWeapon)
	{
		if (!Replication.IsServer() || !weapon
			|| !m_bTWSmokeGrenadeColorRemembered)
		{
			return;
		}

		TW_ColorSelectableSmokeGrenadeComponent selection =
			TW_FindSmokeGrenadeSelection(weapon);
		if (!selection)
			return;

		if (!selection.ApplyRememberedColor(
			m_iTWSmokeGrenadeRedQuantized,
			m_iTWSmokeGrenadeGreenQuantized,
			m_iTWSmokeGrenadeBlueQuantized
		))
		{
			return;
		}

		PrintFormat(
			"TW_SMOKE_GRENADE event=color_restored rgb30=%1,%2,%3",
			m_iTWSmokeGrenadeRedQuantized,
			m_iTWSmokeGrenadeGreenQuantized,
			m_iTWSmokeGrenadeBlueQuantized,
			level: LogLevel.DEBUG
		);
	}

	protected TW_ColorSelectableSmokeGrenadeComponent TW_FindSmokeGrenadeSelection(
		BaseWeaponComponent weapon)
	{
		if (!weapon)
			return null;

		IEntity weaponEntity = weapon.GetOwner();
		WeaponSlotComponent weaponSlot = WeaponSlotComponent.Cast(weapon);
		if (weaponSlot && weaponSlot.GetWeaponEntity())
			weaponEntity = weaponSlot.GetWeaponEntity();
		if (!weaponEntity)
			return null;

		return TW_ColorSelectableSmokeGrenadeComponent.Cast(
			weaponEntity.FindComponent(
				TW_ColorSelectableSmokeGrenadeComponent
			)
		);
	}

	protected void TW_OnGrenadeThrown(
		int playerId,
		BaseWeaponComponent weapon,
		IEntity projectile)
	{
		if (!weapon || !projectile)
			return;

		TW_ColorSelectableSmokeGrenadeComponent target =
			TW_ColorSelectableSmokeGrenadeComponent.Cast(
				projectile.FindComponent(
					TW_ColorSelectableSmokeGrenadeComponent
				)
			);
		if (!target)
			return;

		RplComponent targetReplication = RplComponent.Cast(
			projectile.FindComponent(RplComponent)
		);
		if (targetReplication && targetReplication.IsProxy())
			return;

		TW_ColorSelectableSmokeGrenadeComponent source =
			TW_FindSmokeGrenadeSelection(weapon);
		if (!source)
			return;

		if (source == target)
			return;

		target.CopyColorFrom(source);
	}
}
