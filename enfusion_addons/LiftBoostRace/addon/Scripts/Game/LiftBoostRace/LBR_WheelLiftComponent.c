#ifdef WORKBENCH
class LBR_WheelLiftEdit
{
	ref array<ref ContainerIdPathEntry> m_Path;
	string m_sKey;
	string m_sBefore;
	string m_sAfter;

	void LBR_WheelLiftEdit(array<ref ContainerIdPathEntry> path, BaseContainer source, string key, string before, string after)
	{
		m_Path = path;
		m_sKey = key;
		if (source.IsVariableSetDirectly(key)) m_sBefore = before;
		m_sAfter = after;
	}
}
#endif

[ComponentEditorProps(category: "GameScripted/Lift, Boost, Race", description: "Raises a wheeled vehicle's body above its wheels and matches its suspension travel.")]
class LBR_WheelLiftComponentClass : ScriptComponentClass
{
#ifdef WORKBENCH
	static override bool _WB_OnKeyChanged(WorldEditorAPI api, IEntityComponentSource compSrc, IEntitySource entSrc, string key, BaseContainerList ownerContainers, IEntitySource parent)
	{
		if (key != "m_fWheelLift" || api.UndoOrRedoIsRestoring())
			return false;

		float lift, appliedLift;
		if (!compSrc.Get(key, lift) || !compSrc.Get("m_fAppliedLift", appliedLift))
			return false;
		float delta = lift - appliedLift;
		if (Math.AbsFloat(delta) < 0.000001)
			return false;

		int liftIndex = -1;
		int simulationIndex = -1;
		IEntityComponentSource simulation;
		for (int index = 0; index < entSrc.GetComponentCount(); index++)
		{
			IEntityComponentSource candidate = entSrc.GetComponent(index);
			if (candidate.GetClassName() == compSrc.GetClassName())
				liftIndex = index;
			if (candidate.GetClassName() == "VehicleWheeledSimulation")
			{
				simulation = candidate;
				simulationIndex = index;
			}
		}
		if (liftIndex < 0)
			return false;

		array<ref ContainerIdPathEntry> liftPath = {new ContainerIdPathEntry("components", liftIndex)};
		array<ref LBR_WheelLiftEdit> edits = {};
		IEntity owner = api.SourceToEntity(entSrc);
		bool ready = owner && simulation && CollectSuspensionEdits(owner, simulation, simulationIndex, delta, edits);
		if (ready && (!api.IsPrefabEditMode() || entSrc.GetParent()))
		{
			vector coords;
			ready = entSrc.Get("coords", coords);
			vector shift = owner.GetTransformAxis(1) * delta;
			if (owner.GetParent())
				shift = owner.GetParent().VectorToLocal(shift);
			edits.Insert(new LBR_WheelLiftEdit(null, entSrc, "coords", coords.ToString(false), (coords + shift).ToString(false)));
		}
		edits.Insert(new LBR_WheelLiftEdit(liftPath, compSrc, "m_fAppliedLift", appliedLift.ToString(), lift.ToString()));

		bool ownSequence = !api.IsEditSequenceActive(entSrc);
		bool beganSequence = ownSequence && api.BeginEditSequence(entSrc);
		if (!ready || (ownSequence && !beganSequence) || !ApplyEdits(api, entSrc, edits))
		{
			if (compSrc.IsVariableSetDirectly("m_fAppliedLift"))
				api.SetVariableValue(entSrc, liftPath, key, appliedLift.ToString());
			else
				api.ClearVariableValue(entSrc, liftPath, key);
			Print("LBR Wheel Lift requires a valid wheeled simulation, suspension and wheel pivots.", LogLevel.WARNING);
		}
		if (beganSequence)
			api.EndEditSequence(entSrc);
		return false;
	}

	protected static bool CollectSuspensionEdits(IEntity owner, IEntityComponentSource simulation, int simulationIndex, float delta, array<ref LBR_WheelLiftEdit> edits)
	{
		BaseContainer wheeled = simulation.GetObject("Simulation");
		if (!wheeled)
			return false;
		BaseContainerList axles = wheeled.GetObjectArray("Axles");
		if (!axles || axles.Count() == 0)
			return false;

		Animation animation = owner.GetAnimation();
		for (int axleIndex = 0; axleIndex < axles.Count(); axleIndex++)
		{
			BaseContainer axle = axles.Get(axleIndex);
			BaseContainer suspension = axle.GetObject("Suspension");
			BaseContainerList wheels = axle.GetObjectArray("WheelPositions");
			float travel;
			if (!suspension || !suspension.Get("MaxTravelUp", travel) || travel + delta < 0 || !wheels || wheels.Count() == 0)
				return false;

			array<ref ContainerIdPathEntry> suspensionPath = {
				new ContainerIdPathEntry("components", simulationIndex),
				new ContainerIdPathEntry("Simulation"),
				new ContainerIdPathEntry("Axles", axleIndex),
				new ContainerIdPathEntry("Suspension")
			};
			edits.Insert(new LBR_WheelLiftEdit(suspensionPath, suspension, "MaxTravelUp", travel.ToString(), (travel + delta).ToString()));

			for (int wheelIndex = 0; wheelIndex < wheels.Count(); wheelIndex++)
			{
				BaseContainer wheel = wheels.Get(wheelIndex);
				vector offset;
				string pivot;
				if (!wheel.Get("Offset", offset) || !wheel.Get("PivotID", pivot))
					return false;

				// WheelPosition.Offset uses the pivot's axes. Keep the original stance in that space.
				vector down = -vector.Up;
				if (!pivot.IsEmpty())
				{
					vector pose[4];
					if (!animation) return false;
					TNodeId bone = animation.GetBoneIndex(pivot);
					if (bone == -1 || !animation.GetBoneMatrix(bone, pose))
						return false;
					down = down.InvMultiply3(pose);
				}
				array<ref ContainerIdPathEntry> wheelPath = {
					new ContainerIdPathEntry("components", simulationIndex),
					new ContainerIdPathEntry("Simulation"),
					new ContainerIdPathEntry("Axles", axleIndex),
					new ContainerIdPathEntry("WheelPositions", wheelIndex)
				};
				edits.Insert(new LBR_WheelLiftEdit(wheelPath, wheel, "Offset", offset.ToString(false), (offset + down * delta).ToString(false)));
			}
		}
		return true;
	}

	protected static bool ApplyEdits(WorldEditorAPI api, IEntitySource source, array<ref LBR_WheelLiftEdit> edits)
	{
		// Write through the edited instance so inherited containers keep their own values.
		for (int index = 0; index < edits.Count(); index++)
		{
			LBR_WheelLiftEdit edit = edits[index];
			if (api.SetVariableValue(source, edit.m_Path, edit.m_sKey, edit.m_sAfter))
				continue;
			for (int previous = index - 1; previous >= 0; previous--)
			{
				LBR_WheelLiftEdit applied = edits[previous];
				if (applied.m_sBefore.IsEmpty())
					api.ClearVariableValue(source, applied.m_Path, applied.m_sKey);
				else
					api.SetVariableValue(source, applied.m_Path, applied.m_sKey, applied.m_sBefore);
			}
			return false;
		}
		return true;
	}
#endif
}

class LBR_WheelLiftComponent : ScriptComponent
{
	[Attribute("0", UIWidgets.EditBox, "Body lift in metres. Workbench updates wheel offsets, compression travel and the placed vehicle's height. Droop is unchanged.", "0 1 0.005")]
	protected float m_fWheelLift;

	[Attribute("0", UIWidgets.None)]
	protected float m_fAppliedLift;

	[Attribute(desc: "Top-level suspension bones shifted by the LBR_WheelLift animation signal. Used to preview lift in the editor.")]
	protected ref array<string> m_aSuspensionBones;

	protected SignalsManagerComponent m_Signals;
	protected int m_iPhysicsActiveSignal;

	void LBR_WheelLiftComponent(IEntityComponentSource src, IEntity ent, IEntity parent)
	{
		SetEventMask(ent, EntityEvent.INIT | EntityEvent.FRAME | EntityEvent.PHYSICSACTIVE);
	}

	override void EOnInit(IEntity owner)
	{
		m_Signals = SignalsManagerComponent.Cast(owner.FindComponent(SignalsManagerComponent));
		if (!m_Signals)
			return;

		m_iPhysicsActiveSignal = m_Signals.AddOrFindSignal("LBR_PhysicsActive");
		Physics physics = owner.GetPhysics();
		EOnPhysicsActive(owner, physics && physics.IsActive());
		m_Signals.SetSignalValue(m_Signals.AddOrFindSignal("LBR_WheelLift"), m_fWheelLift);
	}

	override void EOnFrame(IEntity owner, float timeSlice)
	{
		// Wake world-placed cars once so the suspension settles at the authored height.
		ClearEventMask(owner, EntityEvent.FRAME);
		Physics physics = owner.GetPhysics();
		if (physics && physics.IsDynamic() && !SCR_Global.IsEditMode())
			physics.SetActive(ActiveState.ACTIVE);
	}

	override void EOnPhysicsActive(IEntity owner, bool activeState)
	{
		if (!m_Signals)
			return;
		float active;
		if (activeState)
			active = 1;
		m_Signals.SetSignalValue(m_iPhysicsActiveSignal, active);
	}

#ifdef WORKBENCH
	protected ref array<TNodeId> m_aBoneIndices = {};

	protected vector GetSuspensionOffset(string boneName)
	{
		return vector.Zero;
	}

	override int _WB_GetAfterWorldUpdateSpecs(IEntity owner, IEntitySource src)
	{
		if (m_aSuspensionBones && !m_aSuspensionBones.IsEmpty())
			return EEntityFrameUpdateSpecs.CALL_WHEN_ENTITY_VISIBLE;
		return 0;
	}

	override void _WB_AfterWorldUpdate(IEntity owner, float timeSlice)
	{
		Animation animation = owner.GetAnimation();
		if (!animation || !m_aSuspensionBones)
			return;
		if (m_aBoneIndices.Count() != m_aSuspensionBones.Count())
		{
			m_aBoneIndices.Clear();
			foreach (string name : m_aSuspensionBones)
				m_aBoneIndices.Insert(animation.GetBoneIndex(name));
		}

		vector down = -vector.Up * m_fWheelLift;
		foreach (int index, TNodeId bone : m_aBoneIndices)
		{
			vector pose[4], offset[4];
			if (bone == -1 || !animation.GetBoneMatrix(bone, pose))
				continue;
			// SetBoneMatrix takes an additive bone-local transform.
			Math3D.MatrixIdentity4(offset);
			vector placement = down + GetSuspensionOffset(m_aSuspensionBones[index]);
			offset[3] = placement.InvMultiply3(pose);
			animation.SetBoneMatrix(owner, bone, offset);
		}
		owner.Update();
	}
#endif
}
