[ComponentEditorProps(category: "GameScripted/Catalina Boat Mixer", description: "Turns an independent dashboard compass needle toward north.")]
class CBM_CompassNeedleComponentClass : ScriptGameComponentClass
{
}

//! The face and spindle stay fixed to the boat; only the separate needle turns. The game's
//! compass convention is world +Z north and +X east. Each rendering client reads the already
//! replicated boat transform and counter-rotates its local needle, including on remote proxies.
class CBM_CompassNeedleComponent : ScriptGameComponent
{
	[Attribute("0", UIWidgets.EditBox, "Degrees added to needle rotation. Zero for a needle modelled along local +Z.", params: "-180 180 0.1")]
	protected float m_fNorthOffsetDegrees;

	[Attribute("0.35", UIWidgets.EditBox, "Seconds for the needle to settle toward north. Zero follows instantly.", params: "0 5 0.01")]
	protected float m_fSettlingSeconds;

	protected CBM_HelmComponent m_Helm;
	//! Slot-authored local transform, before the needle turns around its spindle.
	protected vector m_vRest[4];
	protected float m_fShownAngle;
	protected bool m_bInitialised;

	//------------------------------------------------------------------------------------------------
	//! Signed shortest angle, including the crossing between 359 and 0 degrees.
	static float Wrap180(float degrees)
	{
		return degrees - Math.Floor((degrees + 180) / 360) * 360;
	}

	//------------------------------------------------------------------------------------------------
	//! The game's horizontal north convention: zero along world +Z, clockwise through +X.
	static float HeadingDegrees(vector forward)
	{
		return Math.Atan2(forward[0], forward[2]) * Math.RAD2DEG;
	}

	//------------------------------------------------------------------------------------------------
	//! Frame-rate independent, damped travel by the shortest arc.
	static float SettleAngle(float shown, float target, float timeSlice, float settlingSeconds)
	{
		if (timeSlice <= 0)
			return shown;

		if (settlingSeconds <= 0)
			return Wrap180(target);

		float follow = 1 - Math.Pow(2.718281828, -timeSlice / settlingSeconds);
		return Wrap180(shown + Wrap180(target - shown) * follow);
	}

	//------------------------------------------------------------------------------------------------
	override void OnPostInit(IEntity owner)
	{
		super.OnPostInit(owner);
		if (SCR_Global.IsEditMode() || System.IsConsoleApp())
			return;

		SetEventMask(owner, EntityEvent.FRAME);
	}

	//------------------------------------------------------------------------------------------------
	override bool OnTicksOnRemoteProxy()
	{
		return true;
	}

	//------------------------------------------------------------------------------------------------
	override void EOnFrame(IEntity owner, float timeSlice)
	{
		if (!m_Helm)
		{
			// Slot parts attach after initialisation. Wait until the boat is the parent.
			m_Helm = CBM_HelmComponent.Find(owner.GetParent());
			if (!m_Helm)
				return;

			owner.GetLocalTransform(m_vRest);
		}

		IEntity boat = m_Helm.GetOwner();
		vector forward = boat.GetTransformAxis(2);
		// If the hull stands nearly vertical, its bow gives no useful horizontal heading.
		if (forward[0] * forward[0] + forward[2] * forward[2] < 0.0001)
			return;

		float target = Wrap180(m_fNorthOffsetDegrees - HeadingDegrees(forward));
		if (!m_bInitialised)
		{
			// A newly spawned boat starts at its true bearing, without sweeping from the FBX pose.
			m_fShownAngle = target;
			m_bInitialised = true;
		}
		else
		{
			m_fShownAngle = SettleAngle(m_fShownAngle, target, timeSlice, m_fSettlingSeconds);
		}

		float radians = m_fShownAngle * Math.DEG2RAD;
		float cos = Math.Cos(radians);
		float sin = Math.Sin(radians);
		vector rotated[4];
		rotated[0] = m_vRest[0] * cos - m_vRest[2] * sin;
		rotated[1] = m_vRest[1];
		rotated[2] = m_vRest[0] * sin + m_vRest[2] * cos;
		rotated[3] = m_vRest[3];
		owner.SetLocalTransform(rotated);
	}
}
