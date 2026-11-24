// Vanilla flare variants use the same particles; their light supplies color.
// Keep color on the instance, never on the shared SCR_BaseLightData prefab.
[ComponentEditorProps(category: "GameScripted/TastyWax/Flares")]
class TW_FlareEffectComponentClass : SCR_FlareEffectComponentClass {}

class TW_FlareEffectComponent : SCR_FlareEffectComponent
{
	[RplProp(onRplName: "OnColorReady")]
	protected int m_iColor = -1;
	protected ref Color m_Color;
	protected ref Color m_LightColor;
	protected static const float MAX_COLOR_BRIGHTNESS_BOOST = 3.0;

	// Called before launching a scripted flare, or while the native handheld
	// deployment effect constructs its submunition.
	bool ConfigureColor(int packedRGB)
	{
		RplComponent replication = RplComponent.Cast(GetOwner().FindComponent(RplComponent));
		if (m_iColor != -1 || Replication.IsClient() || (replication && replication.IsProxy()))
			return false;
		m_iColor = packedRGB & 0xFFFFFF;
		OnColorReady();
		Replication.BumpMe();
		return true;
	}

	int GetPackedColor() { return m_iColor; }

	override void OnPostInit(IEntity owner)
	{
		int color;
		if (TW_FlareDeploymentColor.TryGetColor(color)) ConfigureColor(color);
		super.OnPostInit(owner);
		if (m_iColor != -1) OnColorReady();
	}

	protected void OnColorReady()
	{
		if (m_iColor < 0) return;
		m_Color = Color.FromRGBA((m_iColor >> 16) & 255, (m_iColor >> 8) & 255, m_iColor & 255, 255);
		// FromRGBA supplies the same linear channel values already used by our
		// lights. Normalize only for luminance estimation, preserving the user's
		// selected brightness in the final color. Black needs no compensation.
		float value = Math.Max(m_Color.R(), Math.Max(m_Color.G(), m_Color.B()));
		float boost = 1.0;
		if (value > 0)
		{
			float luminance = (0.2126 * m_Color.R() + 0.7152 * m_Color.G()
				+ 0.0722 * m_Color.B()) / value;
			boost = Math.Clamp(1.0 / luminance, 1.0, MAX_COLOR_BRIGHTNESS_BOOST);
		}
		// Keep HDR channels as floats: packing back to RGB8 would clip the boost.
		// Scaling the light color preserves native LV and its flicker unchanged.
		m_LightColor = new Color(m_Color.R() * boost, m_Color.G() * boost,
			m_Color.B() * boost, 1.0);
		if (m_ComponentData)
			ToggleLight(GetInitialState(), true, false);
		ApplyRuntimeColor();
	}

	// The first light is created only after its fixed shot color is available,
	// including on replicas. There is no default-white startup frame.
	override void ToggleLight(bool turnOn, bool skipTransition = false, bool playSound = true)
	{
		if (turnOn && m_iColor < 0) return;
		super.ToggleLight(turnOn, skipTransition, playSound);
		ApplyRuntimeColor();
	}

	override void EOnFixedFrame(IEntity owner, float timeSlice)
	{
		if (!m_Color || !m_aLights) return;
		super.EOnFixedFrame(owner, timeSlice);
		// Vanilla flickering reapplies its authored white. Retain its intensity
		// calculation, then reapply the shot's compensated light color.
		if (m_fTimer == 0) ApplyRuntimeColor();
	}

	protected void ApplyRuntimeColor()
	{
		if (!m_LightColor || !m_aLights || !m_bIsOn) return;
		foreach (LightEntity light : m_aLights)
			light.SetColor(m_LightColor, m_fCurLV);
	}
}

// Attached to the native rocket stage; SubmunitionEffect retains its native
// delay, sound, velocity and deployment. Its paired effects scope the handoff.
[ComponentEditorProps(category: "GameScripted/TastyWax/Flares")]
class TW_FlareProjectileColorComponentClass : ScriptComponentClass {}

class TW_FlareProjectileColorComponent : ScriptComponent
{
	[RplProp()]
	protected int m_iColor = 0xFFFFFF;
	protected bool m_bConfigured;

	bool ConfigureColor(int packedRGB)
	{
		RplComponent replication = RplComponent.Cast(GetOwner().FindComponent(RplComponent));
		if (m_bConfigured || Replication.IsClient() || (replication && replication.IsProxy())) return false;
		m_iColor = packedRGB & 0xFFFFFF;
		m_bConfigured = true;
		Replication.BumpMe();
		return true;
	}

	int GetPackedColor() { return m_iColor; }
}

// Native projectile effects execute in array order. Scope the color around
// SubmunitionEffect's synchronous spawn, then immediately discard the context.
// A stack also keeps nested deployments from overwriting another shot.
class TW_FlareDeploymentColor
{
	protected static ref array<int> s_Colors = {};

	static void Begin(int color) { s_Colors.Insert(color); }
	static void End()
	{
		if (!s_Colors.IsEmpty()) s_Colors.Remove(s_Colors.Count() - 1);
	}
	static bool TryGetColor(out int color)
	{
		if (s_Colors.IsEmpty()) return false;
		color = s_Colors[s_Colors.Count() - 1];
		return true;
	}
}

class TW_FlareColorBeginEffect : BaseProjectileEffect
{
	protected IEntity m_Owner;
	override void OnInit(IEntity owner) { m_Owner = owner; }
	override void OnEffect(IEntity pHitEntity, inout vector outMat[3], IEntity damageSource, notnull Instigator instigator, string colliderName, float speed)
	{
		TW_FlareProjectileColorComponent color = TW_FlareProjectileColorComponent.Cast(m_Owner.FindComponent(TW_FlareProjectileColorComponent));
		if (color) TW_FlareDeploymentColor.Begin(color.GetPackedColor());
		else TW_FlareDeploymentColor.Begin(0xFFFFFF);
		SetHasFinished(true);
	}
}

class TW_FlareColorEndEffect : BaseProjectileEffect
{
	override void OnEffect(IEntity pHitEntity, inout vector outMat[3], IEntity damageSource, notnull Instigator instigator, string colliderName, float speed)
	{
		TW_FlareDeploymentColor.End();
		SetHasFinished(true);
	}
}
