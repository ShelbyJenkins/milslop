#ifdef WORKBENCH
modded class BB_DockCouplerComponent
{
	protected ref array<IEntity> m_aPlacedCandidates = {};

	static const float PLACED_SEARCH_DISTANCE = 5;
	static const float PLACED_SEARCH_ANGLE = 20;

	IEntity FindPlacedNeighbour(out float pinError, out float angle)
	{
		IEntity source = GetOwner().GetParent();
		if (!source || !FindSolver())
			return null;

		vector pinLocal[4], sourceWorld[4];
		GetOwner().GetLocalTransform(pinLocal);
		source.GetWorldTransform(sourceWorld);
		vector pin = PointInFrame(sourceWorld, pinLocal[3]);
		vector matePin = Vector(pinLocal[3][0], pinLocal[3][1], m_Solver.GetTargetEndZ());
		m_aPlacedCandidates.Clear();
		float searchDistance = Math.Max(PLACED_SEARCH_DISTANCE, m_Solver.GetCaptureDistance());
		GetOwner().GetWorld().QueryEntitiesBySphere(PointInFrame(sourceWorld, GetSeamOffset()), searchDistance, AddPlacedCandidate);

		IEntity nearest;
		pinError = searchDistance;
		angle = 0;
		float minimumAxisDot = Math.Cos(Math.Max(PLACED_SEARCH_ANGLE, m_Solver.GetCaptureAngle()) * Math.DEG2RAD);
		foreach (IEntity candidate : m_aPlacedCandidates)
		{
			vector candidateWorld[4];
			candidate.GetWorldTransform(candidateWorld);
			float error = vector.Distance(pin, PointInFrame(candidateWorld, matePin));
			float axisDot = Math.Min(vector.Dot(sourceWorld[2], candidateWorld[2]), vector.Dot(sourceWorld[1], candidateWorld[1]));
			if (error > pinError || axisDot < minimumAxisDot)
				continue;

			nearest = candidate;
			pinError = error;
			angle = Math.Acos(Math.Clamp(axisDot, -1, 1)) * Math.RAD2DEG;
		}
		m_aPlacedCandidates.Clear();
		return nearest;
	}

	protected bool AddPlacedCandidate(IEntity entity)
	{
		if (entity != GetOwner().GetParent() && entity.FindComponent(BB_DockJointSolverComponent))
			m_aPlacedCandidates.Insert(entity);
		return true;
	}

	vector GetSeamOffset()
	{
		if (!FindSolver())
			return vector.Zero;

		vector pinLocal[4];
		GetOwner().GetLocalTransform(pinLocal);
		return Vector(0, 0, pinLocal[3][2] - m_Solver.GetTargetEndZ());
	}

	override int _WB_GetAfterWorldUpdateSpecs(IEntity owner, IEntitySource src)
	{
		return EEntityFrameUpdateSpecs.CALL_WHEN_ENTITY_VISIBLE;
	}

	override void _WB_AfterWorldUpdate(IEntity owner, float timeSlice)
	{
		if (!SCR_Global.IsEditMode())
			return;

		float pinError, angle;
		IEntity neighbour = FindPlacedNeighbour(pinError, angle);
		if (!neighbour)
			return;

		vector pinLocal[4], neighbourWorld[4];
		owner.GetLocalTransform(pinLocal);
		neighbour.GetWorldTransform(neighbourWorld);
		vector pin = owner.GetOrigin();
		vector matePin = PointInFrame(neighbourWorld, Vector(pinLocal[3][0], pinLocal[3][1], m_Solver.GetTargetEndZ()));
		int color = Color.FromRGBA(60, 220, 90, 255).PackToInt();
		if (pinError > m_Solver.GetConnectionTolerance() || angle > m_Solver.GetAlignmentTolerance())
		{
			if (pinError <= m_Solver.GetCaptureDistance() && angle <= m_Solver.GetCaptureAngle())
				color = Color.FromRGBA(245, 180, 40, 255).PackToInt();
			else
				color = Color.FromRGBA(240, 60, 50, 255).PackToInt();
			string text = string.Format("%1 m, %2 deg", pinError.ToString(-1, 3), angle.ToString(-1, 1));
			DebugTextWorldSpace.Create(owner.GetWorld(), text, DebugTextFlags.ONCE | DebugTextFlags.CENTER | DebugTextFlags.FACE_CAMERA, pin[0], pin[1] + 1.5, pin[2], 16, color);
		}

		ShapeFlags flags = ShapeFlags.VISIBLE | ShapeFlags.NOZBUFFER | ShapeFlags.ONCE | ShapeFlags.WIREFRAME;
		Shape.CreateSphere(color, flags, pin, 0.2);
		Shape.CreateSphere(color, flags, matePin, 0.2);
		vector line[2];
		line[0] = pin;
		line[1] = matePin;
		Shape.CreateLines(color, flags, line, 2);
	}
}

modded class BB_DockJointSolverComponent
{
	override array<ref WB_UIMenuItem> _WB_GetContextMenuItems(IEntity owner)
	{
		return { new WB_UIMenuItem("Align the docks after this one on their seams", 0) };
	}

	override void _WB_OnContextMenu(IEntity owner, int id)
	{
		GenericEntity dock = GenericEntity.Cast(owner);
		if (id != 0 || !dock)
			return;

		WorldEditorAPI api = dock._WB_GetEditorAPI();
		if (!api)
			return;

		array<IEntitySource> chain = {api.EntityToSource(owner)};
		IEntity previous = owner;
		while (true)
		{
			BB_DockCouplerComponent coupler = BB_DockCouplerComponent.FindOnDock(previous);
			if (!coupler)
				break;

			float pinError, angle;
			IEntity next = coupler.FindPlacedNeighbour(pinError, angle);
			if (!next || next.GetParent() != owner.GetParent() || chain.Contains(api.EntityToSource(next)))
				break;

			chain.Insert(api.EntityToSource(next));
			previous = next;
		}

		string firstName = owner.GetName();
		vector angles;
		chain[0].Get("angles", angles);
		if (!api.BeginEntityAction("Align Baiae Bridge docks"))
			return;

		// Edits can rebuild entities; retain sources and fetch each entity again.
		int cleared;
		foreach (IEntitySource clearedSource : chain)
			cleared += ClearSavedFittingTransforms(api, clearedSource);

		vector placed[4];
		api.SourceToEntity(chain[0]).GetLocalTransform(placed);
		int aligned;
		for (int index = 1; index < chain.Count(); index++)
		{
			BB_DockCouplerComponent seamCoupler = BB_DockCouplerComponent.FindOnDock(api.SourceToEntity(chain[index - 1]));
			if (!seamCoupler)
				break;

			vector offset = seamCoupler.GetSeamOffset();
			placed[3] = placed[3] + placed[0] * offset[0] + placed[1] * offset[1] + placed[2] * offset[2];
			api.SetVariableValue(chain[index], null, "coords", VectorText(placed[3]));
			api.SetVariableValue(chain[index], null, "angles", VectorText(angles));
			aligned++;
		}
		api.EndEntityAction();
		Print(string.Format("BB_DockJointSolverComponent: aligned %1 docks after %2 on their seams and cleared %3 saved fitting transform values", aligned, firstName, cleared), LogLevel.NORMAL);
	}

	protected static string VectorText(vector value)
	{
		return string.Format("%1 %2 %3", value[0].ToString(-1, 4), value[1].ToString(-1, 4), value[2].ToString(-1, 4));
	}

	// Clear inherited prefab children only; world-added children keep their placement.
	protected static int ClearSavedFittingTransforms(WorldEditorAPI api, IEntitySource placed)
	{
		BaseContainer prefab = placed.GetAncestor();
		if (!prefab)
			return 0;

		array<string> keys = {"coords", "angles", "scale"};
		int cleared;
		for (int i = 0; i < placed.GetNumChildren(); i++)
		{
			IEntitySource child = placed.GetChild(i);
			if (!child)
				continue;

			BaseContainer ancestor = child.GetAncestor();
			if (!IsPrefabChild(prefab, ancestor) && !(ancestor && ancestor.GetParent()))
				continue;

			foreach (string key : keys)
			{
				if (child.IsVariableSetDirectly(key) && api.ClearVariableValue(child, null, key))
					cleared++;
			}
			cleared += ClearSavedFittingTransforms(api, child);
		}
		return cleared;
	}

	protected static bool IsPrefabChild(BaseContainer prefab, BaseContainer ancestor)
	{
		if (!ancestor)
			return false;

		for (int i = 0; i < prefab.GetNumChildren(); i++)
		{
			if (prefab.GetChild(i) == ancestor)
				return true;
		}
		return false;
	}
}
#endif
