[ComponentEditorProps(category: "GameScripted/MotorPool/Testing", description: "Local chase camera for watching a named entity in a test world. Disable it to use the normal game camera.")]
class MP_RaceCameraComponentClass : ScriptComponentClass {}

class MP_RaceCameraComponent : ScriptComponent
{
	[Attribute("1", UIWidgets.CheckBox, "Follow the named entity while this test world runs.")]
	protected bool m_bEnabled;
	[Attribute("", UIWidgets.EditBox, "World entity name of the vehicle to watch.")]
	protected string m_sVehicle;
	[Attribute("26", UIWidgets.EditBox, "Chase camera distance in metres.", "8 80 1")]
	protected float m_fDistance;
	protected SCR_CameraBase m_Camera;
	protected CameraBase m_PreviousCamera;

	override void OnPostInit(IEntity owner)
	{
		super.OnPostInit(owner);
		if (SCR_Global.IsEditMode() || System.IsConsoleApp()) return;
		GetGame().GetCallqueue().CallLater(BeginView, 2000, false);
	}

	protected void BeginView()
	{
		if (!m_bEnabled) return;
		GetGame().GetMenuManager().CloseAllMenus();
		SetEventMask(GetOwner(), EntityEvent.FRAME);
	}

	override void EOnFrame(IEntity owner, float timeSlice)
	{
		if (!m_bEnabled)
		{
			ReleaseCamera();
			return;
		}
		IEntity vehicle = owner.GetWorld().FindEntityByName(m_sVehicle);
		if (!vehicle || !ShowCamera(owner.GetWorld())) return;
		vector pose[4];
		vehicle.GetWorldTransform(pose);
		vector position = pose[3] - pose[2] * m_fDistance + pose[0] * m_fDistance * 0.55 + Vector(0, m_fDistance * 0.55, 0);
		vector transform[4];
		Math3D.DirectionAndUpMatrix((pose[3] + pose[2] * 12 - position).Normalized(), vector.Up, transform);
		transform[3] = position;
		m_Camera.SetWorldTransform(transform);
	}

	protected bool ShowCamera(BaseWorld world)
	{
		CameraManager cameras = GetGame().GetCameraManager();
		if (!cameras) return false;
		if (!m_Camera)
		{
			EntitySpawnParams spawn = new EntitySpawnParams();
			spawn.TransformMode = ETransformMode.WORLD;
			m_Camera = SCR_CameraBase.Cast(GetGame().SpawnEntity(SCR_CameraBase, world, spawn));
			if (!m_Camera) return false;
			m_Camera.SetFarPlane(1200);
			m_Camera.SetFOVDegree(85);
			m_PreviousCamera = cameras.CurrentCamera();
		}
		if (cameras.CurrentCamera() != m_Camera) cameras.SetCamera(m_Camera);
		return true;
	}

	protected void ReleaseCamera()
	{
		if (!m_Camera) return;
		CameraManager cameras = GetGame().GetCameraManager();
		if (cameras && cameras.CurrentCamera() == m_Camera)
		{
			if (m_PreviousCamera && !m_PreviousCamera.IsDeleted()) cameras.SetCamera(m_PreviousCamera);
			else cameras.SetCamera(null);
		}
		delete m_Camera;
		m_Camera = null;
		m_PreviousCamera = null;
	}

	override void OnDelete(IEntity owner)
	{
		GetGame().GetCallqueue().Remove(BeginView);
		ReleaseCamera();
		super.OnDelete(owner);
	}
}
