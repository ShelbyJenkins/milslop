class TW_MortarPatternShot
{
	vector Position;
	float Time;
	int Red;
	int Green;
	int Blue;
}

class TW_MortarPatternComponentClass : ScriptComponentClass {}

// Mortar patterns compile the authored spline into the same timed shot list.
class TW_MortarPatternComponent : ScriptComponent
{
	protected static const int MAX_SHOTS = 4096;

	[Attribute("1", UIWidgets.CheckBox, "Begin automatically when the game starts.", category: "Playback")]
	protected bool m_bStartOnPlay;
	[Attribute("5", UIWidgets.EditBox, "Seconds before the first launch after Start().", "0 3600 0.1", category: "Playback")]
	protected float m_fStartDelay;
	[Attribute("1", UIWidgets.EditBox, "Total passes. Zero repeats until Stop() is called or the entity is deleted.", "0 1000 1", category: "Playback")]
	protected int m_iRepeatCount;
	[Attribute("10", UIWidgets.EditBox, "Seconds from the last launch of one pass to the first of the next.", "0.1 3600 0.1", category: "Playback")]
	protected float m_fRepeatDelay;
	[Attribute("0", UIWidgets.CheckBox, "Travel from the last spline point to the first. Color placement remains tied to the authored spline direction.", category: "Placement")]
	protected bool m_bReverse;

	[Attribute("0", UIWidgets.Slider, "Hue at the start of the gradient, in degrees.", "0 360 1", category: "Color")]
	protected float m_fStartHue;
	[Attribute("360", UIWidgets.EditBox, "Signed hue change across the gradient. 360 is a full rainbow; -360 reverses it; zero is one color.", "-3600 3600 1", category: "Color")]
	protected float m_fHueSweep;
	[Attribute("1", UIWidgets.Slider, "Zero is white; one is fully saturated.", "0 1 0.01", category: "Color")]
	protected float m_fSaturation;
	[Attribute("1", UIWidgets.Slider, "HSV brightness. Zero is black; one is full brightness.", "0 1 0.01", category: "Color")]
	protected float m_fBrightness;

	[Attribute("1", UIWidgets.Slider, "Native blast, fragmentation and direct-impact damage multiplier. Zero spares characters, vehicles and buildings, but trees can still fall and helmets can still be knocked off; one keeps native damage.", "0 1 0.01", category: "Damage")]
	protected float m_fDamageScale;

	protected ref array<vector> m_aPath = {};
	protected ref array<float> m_aDistances = {};
	protected ref array<ref TW_MortarPatternShot> m_aShots = {};
	protected float m_fLength;
	protected int m_iNextShot;
	protected int m_iPass;
	protected bool m_bRunning;
	protected WorldTimestamp m_PassStarted;

	override void OnPostInit(IEntity owner)
	{
		super.OnPostInit(owner);
		SetEventMask(owner, EntityEvent.INIT);
	}

	override void EOnInit(IEntity owner)
	{
		if (!SCR_Global.IsEditMode() && m_bStartOnPlay)
			Start();
	}

	// Server only. Repeated Start calls leave the current pass alone.
	bool Start()
	{
		if (SCR_Global.IsEditMode() || Replication.IsClient() || m_bRunning || !GetGame())
			return false;
		string reason;
		if (!BuildPlan(reason))
		{
			PrintFormat("TW_MORTAR_PATTERN event=rejected pattern=%1 reason=%2", GetOwner().GetName(), reason, level: LogLevel.ERROR);
			return false;
		}
		m_bRunning = true;
		m_iPass = 0;
		GetGame().GetCallqueue().CallLater(BeginPass, m_fStartDelay * 1000, false);
		return true;
	}

	// Already launched shells and their effects complete their native lifecycles.
	void Stop()
	{
		m_bRunning = false;
		if (!GetGame())
			return;
		GetGame().GetCallqueue().Remove(BeginPass);
		GetGame().GetCallqueue().Remove(LaunchDueShots);
	}

	bool IsRunning() { return m_bRunning; }

	protected void BeginPass()
	{
		if (!m_bRunning)
			return;
		m_iNextShot = 0;
		m_iPass++;
		ChimeraWorld world = GetOwner().GetWorld();
		m_PassStarted = world.GetServerTimestamp();
		LaunchDueShots();
	}

	protected void LaunchDueShots()
	{
		if (!m_bRunning)
			return;
		ChimeraWorld world = GetOwner().GetWorld();
		float elapsed = world.GetServerTimestamp().DiffSeconds(m_PassStarted);
		while (m_iNextShot < m_aShots.Count())
		{
			TW_MortarPatternShot shot = m_aShots[m_iNextShot];
			if (shot.Time > elapsed)
			{
				GetGame().GetCallqueue().CallLater(LaunchDueShots, Math.Max(1, (shot.Time - elapsed) * 1000), false);
				return;
			}
			if (!LaunchShot(shot))
			{
				PrintFormat("TW_MORTAR_PATTERN event=drop_failed pattern=%1 shot=%2", GetOwner().GetName(), m_iNextShot, level: LogLevel.ERROR);
				Stop();
				return;
			}
			m_iNextShot++;
		}
		if (m_iRepeatCount == 0 || m_iPass < m_iRepeatCount)
			GetGame().GetCallqueue().CallLater(BeginPass, m_fRepeatDelay * 1000, false);
		else
			m_bRunning = false;
	}

	protected bool BuildPlan(out string reason)
	{
		m_aShots.Clear();
		if (m_fStartDelay < 0 || m_iRepeatCount < 0 || m_fRepeatDelay <= 0)
		{
			reason = "invalid_playback_settings";
			return false;
		}
		if (!ReadPath(reason) || !BuildShots(reason))
			return false;
		return !m_aShots.IsEmpty();
	}

	protected bool BuildShots(out string reason) { return false; }

	protected bool UsesNativeEffects() { return false; }

	protected bool UsesShellGlow() { return false; }

	protected bool LaunchShot(TW_MortarPatternShot shot)
	{
		return TW_MortarHEDropComponent.Drop(shot.Position, shot.Red, shot.Green, shot.Blue, UsesNativeEffects(), UsesShellGlow(), m_fDamageScale) != null;
	}

	protected void GetPathTransform(out vector transform[4])
	{
		GetOwner().GetTransform(transform);
	}

	protected bool ReadPath(out string reason)
	{
		m_aPath.Clear();
		m_aDistances.Clear();
		m_fLength = 0;
		SplineShapeEntity spline = SplineShapeEntity.Cast(GetOwner());
		if (!spline || spline.IsClosed())
		{
			reason = "requires_open_spline";
			return false;
		}
		array<vector> localPoints = {};
		spline.GenerateTesselatedShape(localPoints);
		vector transform[4];
		GetPathTransform(transform);
		foreach (vector localPoint : localPoints)
		{
			vector point = localPoint.Multiply4(transform);
			// Spacing and row orientation use map distance, independent of terrain Y.
			point[1] = 0;
			if (!m_aPath.IsEmpty())
			{
				float distance = vector.Distance(m_aPath[m_aPath.Count() - 1], point);
				if (distance <= 0.001)
					continue;
				m_fLength += distance;
			}
			m_aPath.Insert(point);
			m_aDistances.Insert(m_fLength);
		}
		if (m_aPath.Count() < 2)
		{
			reason = "spline_has_no_horizontal_length";
			return false;
		}
		return true;
	}

	protected vector SamplePath(float distance)
	{
		distance = Math.Clamp(distance, 0, m_fLength);
		for (int i = 1; i < m_aPath.Count(); i++)
		{
			if (distance > m_aDistances[i])
				continue;
			float fraction = (distance - m_aDistances[i - 1]) / (m_aDistances[i] - m_aDistances[i - 1]);
			return vector.Lerp(m_aPath[i - 1], m_aPath[i], fraction);
		}
		return m_aPath[m_aPath.Count() - 1];
	}

	protected vector PathDirection(float distance)
	{
		vector direction = SamplePath(distance + 0.5) - SamplePath(distance - 0.5);
		direction.Normalize();
		return direction;
	}

	protected void AddShot(vector position, float time, float colorPosition, float hueOffset = 0)
	{
		TW_MortarPatternShot shot = new TW_MortarPatternShot();
		// Launch above the water surface, not 200 m above a potentially deep seabed.
		position[1] = SCR_TerrainHelper.GetTerrainY(position, GetOwner().GetWorld(), true);
		shot.Position = position;
		shot.Time = time;
		if (UsesNativeEffects())
		{
			shot.Red = 255;
			shot.Green = 130;
			shot.Blue = 57;
		}
		else
			TW_RainbowColor.GetRgb255ForHue(m_fStartHue + m_fHueSweep * colorPosition + hueOffset, m_fSaturation, m_fBrightness, shot.Red, shot.Green, shot.Blue);
		m_aShots.Insert(shot);
	}

	override void OnDelete(IEntity owner)
	{
		Stop();
		super.OnDelete(owner);
	}

#ifdef WORKBENCH
	protected float m_fPreviewRefresh;

	override int _WB_GetAfterWorldUpdateSpecs(IEntity owner, IEntitySource src)
	{
		return EEntityFrameUpdateSpecs.CALL_WHEN_ENTITY_VISIBLE;
	}

	override void _WB_AfterWorldUpdate(IEntity owner, float timeSlice)
	{
		if (!SCR_Global.IsEditMode())
			return;
		m_fPreviewRefresh -= timeSlice;
		if (m_fPreviewRefresh <= 0)
		{
			string reason;
			if (!BuildPlan(reason))
				m_aShots.Clear();
			m_fPreviewRefresh = 0.25;
		}
		// Cap drawing cost independently of the runtime shot budget.
		int stride = Math.Max(1, Math.Ceil(m_aShots.Count() / 512.0));
		for (int i = 0; i < m_aShots.Count(); i += stride)
		{
			TW_MortarPatternShot shot = m_aShots[i];
			Shape.CreateCross(ARGB(255, shot.Red, shot.Green, shot.Blue), ShapeFlags.VISIBLE | ShapeFlags.NOZBUFFER | ShapeFlags.ONCE, shot.Position + "0 0.3 0", 0.8);
		}
		if (m_aShots.IsEmpty())
			return;
		for (int marker = 0; marker < 5; marker++)
		{
			float distance = m_fLength * (marker + 0.5) / 5;
			vector point = SamplePath(distance);
			point[1] = SCR_TerrainHelper.GetTerrainY(point, owner.GetWorld(), true) + 1;
			vector direction = PathDirection(distance);
			if (m_bReverse)
				direction = -direction;
			Shape.CreateArrow(point, point + direction * 4, 0.5, Color.WHITE, ShapeFlags.ONCE | ShapeFlags.NOZBUFFER);
		}
	}
#endif
}
