[ComponentEditorProps(category: "GameScripted/CatalinaBoatMixer", description: "Waterline-to-bottom depth on a boat sounder, using three textured digits.")]
class CBM_DepthSounderComponentClass : ScriptGameComponentClass
{
}

class CBM_DepthSounderComponent : ScriptGameComponent
{
	[Attribute("0 -0.8 0", UIWidgets.EditBox, "Transducer position in boat-local metres. Must be submerged to read.", category: "Measurement")]
	protected vector m_vSensor;

	[Attribute("99.9", UIWidgets.EditBox, "Maximum waterline depth in metres. The three-digit display supports up to 99.9 m.", params: "0.1 99.9", category: "Measurement")]
	protected float m_fMaximumDepth;

	[Attribute("0.25", UIWidgets.EditBox, "Seconds between depth measurements.", params: "0.1 5", category: "Measurement")]
	protected float m_fInterval;

	[Attribute("0.75", UIWidgets.EditBox, "Reading smoothing time in seconds; zero disables smoothing.", params: "0 5", category: "Measurement")]
	protected float m_fSmoothing;

	[Attribute("1", UIWidgets.CheckBox, "Power the sounder only while the engine is running.", category: "Power")]
	protected bool m_bRequireEngine;

	[Attribute("DepthDigit", UIWidgets.EditBox, "Boat slot prefix, followed by 0, 1 and 2 from left to right.", category: "Display")]
	protected string m_sSlotPrefix;

	[Attribute("", UIWidgets.ResourceNamePicker, "Materials in order: digits 0–9, dash, blank.", params: "emat", category: "Display")]
	protected ref array<ResourceName> m_aMaterials;

	// One replicated integer also carries off (-2) and no-return (-1).
	[RplProp()]
	protected int m_iTenths = -2;

	protected int m_iDisplayed = -999;
	protected float m_fElapsed;
	protected float m_fFiltered = -1;
	protected ref array<IEntity> m_aDigits = {};
	protected RplComponent m_Rpl;
	protected bool m_bSlotsReported;

	override void OnPostInit(IEntity owner)
	{
		super.OnPostInit(owner);
		if (SCR_Global.IsEditMode())
			return;

		m_Rpl = RplComponent.Cast(owner.FindComponent(RplComponent));
		if (!m_aMaterials || m_aMaterials.Count() != 12)
			Print("CBM_DepthSounderComponent on " + owner.GetPrefabData().GetPrefabName() + " needs 12 display materials", LogLevel.ERROR);
		SetEventMask(owner, EntityEvent.FRAME);
	}

	override bool OnTicksOnRemoteProxy()
	{
		return true;
	}

	override void EOnFrame(IEntity owner, float timeSlice)
	{
		m_fElapsed += timeSlice;
		if (m_fElapsed < Math.Max(0.1, m_fInterval))
			return;

		float elapsed = m_fElapsed;
		m_fElapsed = 0;
		if (!Replication.IsClient() && (!m_Rpl || !m_Rpl.IsProxy()))
			Measure(owner, elapsed);

		if (!System.IsConsoleApp() && m_iDisplayed != m_iTenths)
			Display(owner);
	}

	protected void Measure(IEntity owner, float elapsed)
	{
		VehicleWheeledSimulation simulation = VehicleWheeledSimulation.Cast(owner.FindComponent(VehicleWheeledSimulation));
		if (m_bRequireEngine && (!simulation || !simulation.EngineIsOn()))
		{
			m_fFiltered = -1;
			Publish(-2);
			return;
		}

		float depth;
		if (!ReadDepth(owner, depth))
		{
			m_fFiltered = -1;
			Publish(-1);
			return;
		}

		if (m_fFiltered < 0)
			m_fFiltered = depth;
		else
			m_fFiltered += (depth - m_fFiltered) * elapsed / (Math.Max(0, m_fSmoothing) + elapsed);

		Publish(Math.ClampInt(Math.Round(m_fFiltered * 10), 0, 999));
	}

	protected bool ReadDepth(IEntity owner, out float depth)
	{
		BaseWorld world = owner.GetWorld();
		vector sensor = owner.CoordToParent(m_vSensor);
		vector surface;
		EWaterSurfaceType surfaceType;
		vector waterTransform[4];
		vector extents;
		float water;
		if (ChimeraWorldUtils.TryGetWaterSurface(world, sensor, surface, surfaceType, waterTransform, extents))
			water = surface[1];
		else if (world.IsOcean())
			water = world.GetOceanHeight(sensor[0], sensor[2]);
		else
			return false;

		if (sensor[1] >= water)
			return false;

		float maximum = Math.Clamp(m_fMaximumDepth, 0.1, 99.9);
		if (water - sensor[1] >= maximum)
			return false;

		TraceParam trace = new TraceParam();
		trace.Start = sensor;
		trace.End = Vector(sensor[0], water - maximum, sensor[2]);
		trace.Flags = TraceFlags.WORLD | TraceFlags.ENTS;
		trace.LayerMask = EPhysicsLayerPresets.Projectile;
		trace.Exclude = owner;
		float fraction = world.TraceMove(trace, FilterBottom);
		if (fraction >= 1)
			return false;

		vector hit = trace.Start + (trace.End - trace.Start) * fraction;
		depth = water - hit[1];
		return depth >= 0 && depth <= maximum;
	}

	protected bool FilterBottom(notnull IEntity entity)
	{
		IEntity ancestor = entity;
		while (ancestor)
		{
			// Ignore the boat, its attached parts, swimmers and other vehicles.
			if (ancestor == GetOwner() || Vehicle.Cast(ancestor) || ChimeraCharacter.Cast(ancestor))
				return false;
			ancestor = ancestor.GetParent();
		}
		return true;
	}

	protected void Publish(int reading)
	{
		if (m_iTenths == reading)
			return;
		m_iTenths = reading;
		Replication.BumpMe();
	}

	protected void Display(IEntity owner)
	{
		if (!m_aMaterials || m_aMaterials.Count() != 12)
			return;

		if (m_aDigits.Count() != 3)
		{
			SlotManagerComponent slots = SlotManagerComponent.Cast(owner.FindComponent(SlotManagerComponent));
			m_aDigits.Clear();
			for (int index = 0; index < 3; index++)
			{
				EntitySlotInfo slot;
				if (slots)
					slot = slots.GetSlotByName(m_sSlotPrefix + index.ToString());
				if (!slot || !slot.GetAttachedEntity())
				{
					if (!m_bSlotsReported)
						Print("CBM_DepthSounderComponent on " + owner.GetPrefabData().GetPrefabName() + " has no digit in slot " + m_sSlotPrefix + index.ToString(), LogLevel.ERROR);
					m_bSlotsReported = true;
					return;
				}
				m_aDigits.Insert(slot.GetAttachedEntity());
			}
		}

		int digits[3];
		if (m_iTenths < 0)
		{
			int symbol = 10;
			if (m_iTenths == -2)
				symbol = 11;
			digits[0] = symbol;
			digits[1] = symbol;
			digits[2] = symbol;
		}
		else
		{
			digits[0] = m_iTenths / 100;
			digits[1] = (m_iTenths / 10) % 10;
			digits[2] = m_iTenths % 10;
			if (digits[0] == 0)
				digits[0] = 11;
		}

		for (int digit = 0; digit < 3; digit++)
			SCR_Global.SetMaterial(m_aDigits[digit], m_aMaterials[digits[digit]], false);
		m_iDisplayed = m_iTenths;
	}
}
