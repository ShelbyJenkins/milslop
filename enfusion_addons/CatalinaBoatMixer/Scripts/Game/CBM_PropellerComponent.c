[ComponentEditorProps(category: "GameScripted/Catalina Boat Mixer", description: "Spins a propeller part about its shaft by its boat's outboard push.")]
class CBM_PropellerComponentClass : ScriptGameComponentClass
{
}

//! A propeller part's spin. The part hangs in a slot of its boat with its local x along the shaft,
//! pointing ahead, as the bone it hangs on puts it. Every frame, on every machine that draws the
//! boat, remote copies included, it turns about that axis by its spin, a signed share of full spin
//! that closes on the speed that gives its boat's push share, from CBM_HelmComponent.GetPushShare:
//! the share's square root, as a propeller's thrust goes with the square of its speed. It closes at
//! an even rate: the boat's spin-up time from rest to full and its spin-down time from full to rest,
//! which its helm holds. Ahead it turns clockwise seen from astern, as a right-hand propeller does,
//! and astern the other way. A dedicated server draws nothing, so there it does nothing.
//!
//! Short of full spin a frame turns the propeller by the spin's share of half the angle between two
//! of its m_iBlades blades, the fastest turn a frame can show, beyond which the eye reads the blades
//! as standing or turning back. At full spin it stands where it reached full spin and each frame
//! shows it at a random offset of up to the helm's judder share of the angle between two blades, as
//! a fast propeller looks with no motion blur. At rest, at full spin with no judder, or with the
//! camera beyond m_fVisibleDistance, it is not moved.
class CBM_PropellerComponent : ScriptGameComponent
{
	[Attribute("3", UIWidgets.EditBox, "Blades of the propeller, which set the fastest turn a frame can show, and so full spin.", params: "1 12 1")]
	protected int m_iBlades;

	[Attribute("300", UIWidgets.EditBox, "Metres from the camera beyond which the propeller is not moved.", params: "0 5000 1")]
	protected float m_fVisibleDistance;

	protected CBM_HelmComponent m_Helm;
	//! The part's local transform as its slot placed it, which the spin turns about its x.
	protected vector m_vRest[4];
	//! From -1, full spin astern, to 1, full spin ahead.
	protected float m_fSpin;
	//! Degrees the propeller has turned from rest, kept within a turn; at full spin, where the judder
	//! centres.
	protected float m_fAngle;

	//------------------------------------------------------------------------------------------------
	//! A spin closed on a share of full spin by one step at an even rate: away from rest at full
	//! spin over the spin-up seconds, toward rest at full spin over the spin-down seconds.
	static float CloseSpin(float spin, float share, float timeSlice, float spinUpSeconds, float spinDownSeconds)
	{
		float gap = share - spin;
		float seconds = spinDownSeconds;
		if (spin == 0 || gap * spin > 0)
			seconds = spinUpSeconds;

		float most = timeSlice / seconds;
		if (Math.AbsFloat(gap) <= most)
			return share;

		if (gap > 0)
			return spin + most;

		return spin - most;
	}

	//------------------------------------------------------------------------------------------------
	//! The spin, 0 at rest and on a dedicated server, where nothing spins it.
	float GetSpin()
	{
		return m_fSpin;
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
		// Short of full spin the turn is by the frame, so a paused frame must not turn it.
		if (timeSlice <= 0)
			return;

		if (!m_Helm)
		{
			// The slot attaches the part after it initialises, so the boat is found on a frame.
			m_Helm = CBM_HelmComponent.Find(owner.GetParent());
			if (!m_Helm)
				return;

			owner.GetLocalTransform(m_vRest);
		}

		// A propeller's thrust goes with the square of its speed.
		float push = m_Helm.GetPushShare();
		float speed = Math.Sqrt(Math.AbsFloat(push));
		if (push < 0)
			speed = -speed;

		m_fSpin = CloseSpin(m_fSpin, speed, timeSlice, m_Helm.GetPropellerSpinUpSeconds(), m_Helm.GetPropellerSpinDownSeconds());
		bool isFull = Math.AbsFloat(m_fSpin) >= 1;
		float judder = m_Helm.GetPropellerJudder();
		if (m_fSpin == 0 || (isFull && judder <= 0))
			return;

		vector camera[4];
		owner.GetWorld().GetCurrentCamera(camera);
		if (vector.DistanceSq(owner.GetOrigin(), camera[3]) > m_fVisibleDistance * m_fVisibleDistance)
			return;

		float spacing = 360.0 / Math.Max(m_iBlades, 1);
		float shown = m_fAngle;
		if (isFull)
		{
			shown += Math.RandomFloat(-0.5, 0.5) * judder * spacing;
		}
		else
		{
			m_fAngle += m_fSpin * spacing * 0.5;
			m_fAngle -= Math.Floor(m_fAngle / 360) * 360;
			shown = m_fAngle;
		}

		float turn = shown * Math.DEG2RAD;
		float cos = Math.Cos(turn);
		float sin = Math.Sin(turn);
		vector spun[4];
		spun[0] = m_vRest[0];
		// Turning the part's up toward its starboard is clockwise seen from astern.
		spun[1] = m_vRest[1] * cos - m_vRest[2] * sin;
		spun[2] = m_vRest[1] * sin + m_vRest[2] * cos;
		spun[3] = m_vRest[3];
		owner.SetLocalTransform(spun);
	}
}
