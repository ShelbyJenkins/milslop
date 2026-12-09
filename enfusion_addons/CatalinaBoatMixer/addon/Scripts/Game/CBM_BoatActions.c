enum CBM_SequenceHealthTarget
{
	HULL,
	ENGINES,
	WHOLE_BOAT
}

[BaseContainerProps()]
class CBM_HornRule : MP_VehicleSequenceAction
{
	[Attribute("2", UIWidgets.EditBox, "Seconds to sound the ship's horn. Each event restarts the sound, replacing any earlier sequence horn.", params: "0.1 inf 0.1")]
	float m_fDuration;

	override bool Apply(IEntity vehicle, out string reason)
	{
		CBM_HelmComponent helm = CBM_HelmComponent.Cast(vehicle.FindComponent(CBM_HelmComponent));
		reason = "Boat helm or sound is not ready";
		return helm && helm.PlaySequenceHorn(Math.Max(0.1, m_fDuration));
	}
}

[BaseContainerProps()]
class CBM_HealthRule : MP_VehicleSequenceAction
{
	[Attribute("0", UIWidgets.ComboBox, "Hull sets every flotation compartment; Engines sets machinery; Whole Boat sets both. Native Hull HP is the weighted total of hull and engine compartments.", enums: ParamEnumArray.FromEnum(CBM_SequenceHealthTarget))]
	CBM_SequenceHealthTarget m_eTarget;

	[Attribute("100", UIWidgets.Slider, "Remaining health percent to set once. Can damage or repair the selected compartments, but cannot revive a wreck. Retained water drains normally after repair.", params: "0 100 1")]
	float m_fHealthPercent;

	override bool Apply(IEntity vehicle, out string reason)
	{
		CBM_FloodingComponent flooding = CBM_FloodingComponent.Cast(vehicle.FindComponent(CBM_FloodingComponent));
		if (!flooding || !flooding.IsReady()) { reason = "Compartments not ready"; return false; }
		float hullHealth = -1;
		float engineHealth = -1;
		float health = Math.Clamp(m_fHealthPercent * 0.01, 0, 1);
		if (m_eTarget == CBM_SequenceHealthTarget.HULL || m_eTarget == CBM_SequenceHealthTarget.WHOLE_BOAT) hullHealth = health;
		if (m_eTarget == CBM_SequenceHealthTarget.ENGINES || m_eTarget == CBM_SequenceHealthTarget.WHOLE_BOAT) engineHealth = health;
		if (!flooding.SetCompartmentHealth(hullHealth, engineHealth))
			Print("CBM boat events: health action skipped; wrecks cannot be revived", LogLevel.WARNING);
		return true;
	}
}

[BaseContainerProps(visible: false, insertable: false)]
class CBM_BaseFloodingRule : MP_VehicleSequenceAction
{
	[Attribute("", UIWidgets.EditBox, "Compartment Slot numbers on this boat, starting at 0. Copy Slot from its flood compartment components. Empty selects all hull and engine compartments. Duplicate slots are applied once; an invalid slot skips the entire action.")]
	ref array<int> m_aCompartmentSlots;

	float GetFloodPercent() { return 0; }

	override bool Apply(IEntity vehicle, out string reason)
	{
		CBM_FloodingComponent flooding = CBM_FloodingComponent.Cast(vehicle.FindComponent(CBM_FloodingComponent));
		if (!flooding || !flooding.IsReady()) { reason = "Compartments not ready"; return false; }
		if (flooding.IsWrecked()) return true;
		array<int> slots = {};
		if (!m_aCompartmentSlots || m_aCompartmentSlots.IsEmpty())
		{
			for (int index = 0; index < flooding.GetCompartmentCount(); index++) slots.Insert(index);
		}
		else
		{
			foreach (int slot : m_aCompartmentSlots)
			{
				if (slot < 0 || slot >= flooding.GetCompartmentCount())
				{
					PrintFormat("CBM boat events: invalid compartment slot %1; flooding action skipped", slot, level: LogLevel.ERROR);
					return true;
				}
				if (!slots.Contains(slot)) slots.Insert(slot);
			}
		}
		foreach (int selected : slots)
			flooding.SetCompartmentFlooding(selected, GetFloodPercent() * 0.01);
		return true;
	}
}

[BaseContainerProps()]
class CBM_FloodingRule : CBM_BaseFloodingRule
{
	[Attribute("100", UIWidgets.Slider, "Water level to set once in each selected compartment at Start Time: 0 empty, 100 full. Does not change health or hold water; normal fill/drain resumes. Engine water can stop propulsion. Wrecks are skipped.", params: "0 100 1")]
	float m_fFloodPercent;

	override float GetFloodPercent() { return Math.Clamp(m_fFloodPercent, 0, 100); }
}

[BaseContainerProps()]
class CBM_RandomFloodingRule : CBM_BaseFloodingRule
{
	[Attribute("0", UIWidgets.Slider, "Minimum water percent. At Start Time, sample independently once for each selected compartment between the bounds. Does not change health or hold water; normal fill/drain resumes. Engine water can stop propulsion. Wrecks are skipped.", params: "0 100 1")]
	float m_fMinFloodPercent;

	[Attribute("100", UIWidgets.Slider, "Maximum water percent: 0 empty, 100 full. Equal bounds give a fixed value; reversed bounds are accepted.", params: "0 100 1")]
	float m_fMaxFloodPercent;

	override float GetFloodPercent()
	{
		float lower = Math.Clamp(Math.Min(m_fMinFloodPercent, m_fMaxFloodPercent), 0, 100);
		float upper = Math.Clamp(Math.Max(m_fMinFloodPercent, m_fMaxFloodPercent), 0, 100);
		if (lower == upper) return lower;
		return Math.RandomFloatInclusive(lower, upper);
	}
}

[BaseContainerProps()]
class CBM_LowerAnchorRule : MP_VehicleSequenceAction
{
	[Attribute("", UIWidgets.EditBox, "Boat-local Anchor Id values to lower. Empty list selects all anchors on this boat, excluding carried boats. Catalina: bow. Adelaide: bow_port, bow_starboard, stern_port, stern_starboard. Uses normal winch timing and speed/damage checks.")]
	ref array<string> m_aAnchorIds;

	//! Set only by the sequence's spawn option; timed rules use the winch.
	bool m_bImmediate;

	override bool Apply(IEntity vehicle, out string reason)
	{
		array<PM_BoatAnchorComponent> anchors = {};
		if (!m_aAnchorIds || m_aAnchorIds.IsEmpty())
			PM_BoatAnchorComponent.GetOnBoat(vehicle, anchors);
		else
		{
			foreach (string anchorId : m_aAnchorIds)
			{
				PM_BoatAnchorComponent selected = PM_BoatAnchorComponent.FindOnBoat(vehicle, anchorId);
				if (!selected) { reason = "Anchor Id not found on this boat: " + anchorId; return false; }
				if (!anchors.Contains(selected)) anchors.Insert(selected);
			}
		}
		reason = "No anchors ready on this boat";
		if (anchors.IsEmpty()) return false;
		foreach (PM_BoatAnchorComponent pending : anchors)
			if (!pending.IsReady()) return false;
		foreach (PM_BoatAnchorComponent anchor : anchors)
		{
			if (anchor.IsDeployed()) continue;
			if (!anchor.CanLower(reason))
			{
				PrintFormat("CBM boat events: anchor %1 skipped: %2", anchor.GetAnchorLabel(), reason, level: LogLevel.WARNING);
				continue;
			}
			if (m_bImmediate) anchor.LowerAnchor();
			else anchor.BeginOperation(true);
		}
		return true;
	}
}
