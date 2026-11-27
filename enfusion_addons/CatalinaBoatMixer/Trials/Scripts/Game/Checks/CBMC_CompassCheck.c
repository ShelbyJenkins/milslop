//! Verifies the fixed face and independently pivoting needle at a boat's dashboard.
//! A local game turns the hull through all quadrants and across north, checking that the
//! face stays fixed to the hull while the needle continues to point toward game north.
class CBMC_CompassCheck : CBMC_Check
{
	protected ref array<float> m_aHeadings = {0, 90, 180, 270, 359, 1};
	protected IEntity m_Card;
	protected IEntity m_Needle;
	protected vector m_aOriginal[4];
	protected vector m_aCardSlot[4];
	protected bool m_bHaveOriginal;
	protected int m_iStage;
	protected float m_fStageStart;

	override protected float GetCalmSeconds()
	{
		return 2;
	}

	override protected void Begin()
	{
		SlotManagerComponent slots = SlotManagerComponent.Cast(m_Boat.FindComponent(SlotManagerComponent));
		EntitySlotInfo slot;
		if (slots)
			slot = slots.GetSlotByName("CompassCard");

		IEntity card;
		if (slot)
		{
			card = slot.GetAttachedEntity();
			slot.GetModelTransform(m_aCardSlot);
		}

		EntitySlotInfo needleSlot;
		if (slots)
			needleSlot = slots.GetSlotByName("CompassNeedle");
		IEntity needle;
		if (needleSlot)
			needle = needleSlot.GetAttachedEntity();
		CBM_CompassNeedleComponent compass;
		if (needle)
			compass = CBM_CompassNeedleComponent.Cast(needle.FindComponent(CBM_CompassNeedleComponent));

		vector local;
		if (card)
			local = m_Boat.CoordToLocal(card.GetOrigin());

		bool mounted = card && vector.DistanceSq(local, m_aCardSlot[3]) < 0.0001;
		Case("fixed_face_mounted", mounted, string.Format("local=%1", local));
		vector needleLocal;
		if (needle)
			needleLocal = m_Boat.CoordToLocal(needle.GetOrigin());
		bool needleMounted = compass && needle != card && vector.DistanceSq(needleLocal, local) < 0.000001;
		Case("independent_needle_mounted", needleMounted, string.Format("component=%1 local=%2", compass != null, needleLocal));
		if (!mounted || !needleMounted || System.IsConsoleApp())
		{
			Finish();
			return;
		}

		m_Card = card;
		m_Needle = needle;
		m_Boat.GetTransform(m_aOriginal);
		m_bHaveOriginal = true;
		PlaceHeading(m_aHeadings[0]);
	}

	//------------------------------------------------------------------------------------------------
	//! A local game animates the needle; the dedicated-server check only tests the mounting.
	override protected void Update(float t, float timeSlice)
	{
		float waitSeconds = 1.6;
		if (m_iStage == m_aHeadings.Count() - 1)
			waitSeconds = 0.12;

		if (t - m_fStageStart < waitSeconds)
			return;

		float commanded = m_aHeadings[m_iStage];
		float actual = CBM_CompassNeedleComponent.HeadingDegrees(m_Boat.GetTransformAxis(2));
		// The separate mesh's luminous arrowhead is modelled along local +Z.
		vector north = m_Needle.GetTransformAxis(2);
		float horizontal = Math.Sqrt(north[0] * north[0] + north[2] * north[2]);
		float northDot = 0;
		if (horizontal > 0.001)
			northDot = north[2] / horizontal;

		vector local[4];
		m_Needle.GetLocalTransform(local);
		float needleAngle = CBM_CompassNeedleComponent.HeadingDegrees(local[2]);
		bool pass = Math.AbsFloat(CBM_CompassNeedleComponent.Wrap180(actual - commanded)) < 12 && northDot > 0.99;
		Case("needle_points_north_" + commanded.ToString(-1, 0), pass, string.Format("commanded=%1 boat_heading=%2 needle_local_angle=%3 north_dot=%4", commanded.ToString(-1, 1), actual.ToString(-1, 2), needleAngle.ToString(-1, 2), northDot.ToString(-1, 4)));

		vector faceLocal[4];
		m_Card.GetLocalTransform(faceLocal);
		bool faceFixed = vector.DistanceSq(faceLocal[0], m_aCardSlot[0]) < 0.000001
			&& vector.DistanceSq(faceLocal[1], m_aCardSlot[1]) < 0.000001
			&& vector.DistanceSq(faceLocal[2], m_aCardSlot[2]) < 0.000001
			&& vector.DistanceSq(faceLocal[3], m_aCardSlot[3]) < 0.000001;
		Case("face_stays_fixed_" + commanded.ToString(-1, 0), faceFixed, string.Format("face_local_forward=%1", faceLocal[2]));

		m_iStage++;
		if (m_iStage >= m_aHeadings.Count())
		{
			Finish();
			return;
		}

		PlaceHeading(m_aHeadings[m_iStage]);
		m_fStageStart = t;
	}

	//------------------------------------------------------------------------------------------------
	protected void PlaceHeading(float heading)
	{
		Physics physics = m_Boat.GetPhysics();
		if (physics)
		{
			physics.SetVelocity(vector.Zero);
			physics.SetAngularVelocity(vector.Zero);
		}

		vector rotation[3];
		Math3D.AnglesToMatrix(Vector(heading, 0, 0), rotation);
		vector pose[4];
		pose[0] = rotation[0];
		pose[1] = rotation[1];
		pose[2] = rotation[2];
		pose[3] = m_Boat.GetOrigin();
		m_Boat.SetTransform(pose);
	}

	//------------------------------------------------------------------------------------------------
	override protected void End()
	{
		if (m_bHaveOriginal && m_Boat && m_Boat.GetPhysics())
		{
			m_Boat.GetPhysics().SetVelocity(vector.Zero);
			m_Boat.GetPhysics().SetAngularVelocity(vector.Zero);
			m_Boat.SetTransform(m_aOriginal);
		}

		super.End();
	}
}
