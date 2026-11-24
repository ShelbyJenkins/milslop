// Fixed presentation camera for the palette editor world. Workbench requires
// a normal player-spawn completion signal before it dismisses the graphical
// Play loading screen. The fixture therefore spawns its helper body well
// outside the wheel, then this component replaces it with an input-disabled
// camera directly above the palette.

[ComponentEditorProps(category: "GameScripted/TastyWax/Authoring", description: "Activates a fixed top-down camera over the palette wheel")]
class TW_PaletteEditorCameraComponentClass : ScriptComponentClass
{
}

class TW_PaletteEditorCameraComponent : ScriptComponent
{
	protected static const ResourceName CAMERA_PREFAB =
		"{D6DE32D1C0FCC1C7}Prefabs/Editor/Camera/ManualCameraBase.et";
	protected static const int RETRY_DELAY_MS = 100;
	protected static const int MAX_ACTIVATION_ATTEMPTS = 100;

	[Attribute("55", UIWidgets.EditBox, "Height in metres above the wheel center.", "5 500 1", category: "Tasty Wax/Palette Editor Camera")]
	protected float m_fHeight;

	[Attribute("50", UIWidgets.EditBox, "Vertical field of view in degrees.", "10 120 1", category: "Tasty Wax/Palette Editor Camera")]
	protected float m_fFieldOfView;

	[Attribute("1000", UIWidgets.EditBox, "Camera far plane in metres.", "100 10000 10", category: "Tasty Wax/Palette Editor Camera")]
	protected float m_fFarPlane;

	protected IEntity m_Owner;
	protected SCR_ManualCamera m_Camera;
	protected CameraBase m_PreviousCamera;
	protected CameraManager m_CameraManager;
	protected int m_iActivationAttempts;

	override protected void OnPostInit(IEntity owner)
	{
		super.OnPostInit(owner);
		m_Owner = owner;
		if (!GetGame() || System.IsConsoleApp())
			return;
		GetGame().GetCallqueue().CallLater(ActivateCamera,
			RETRY_DELAY_MS, false);
	}

	override void OnDelete(IEntity owner)
	{
		if (GetGame())
		{
			GetGame().GetCallqueue().Remove(ActivateCamera);
			GetGame().GetCallqueue().Remove(MaintainCamera);
		}
		ReleaseCamera();
		m_Owner = null;
		super.OnDelete(owner);
	}

	protected void ActivateCamera()
	{
		if (!m_Owner || m_Owner.IsDeleted() || !GetGame())
			return;

		ArmaReforgerScripted game = GetGame();
		PlayerManager playerManager = game.GetPlayerManager();
		SCR_PlayerController playerController;
		if (playerManager)
		{
			playerController = SCR_PlayerController.Cast(
				playerManager.GetPlayerController(1));
		}
		if (!playerController || !game.GetWorld())
		{
			RetryActivation();
			return;
		}

		// Do not possess the camera until Workbench's normal spawn flow has
		// completed. Taking control earlier leaves graphical Play at 99% even
		// though the game world is already running.
		if (!ChimeraCharacter.Cast(playerController.GetControlledEntity()))
		{
			RetryActivation();
			return;
		}

		m_CameraManager = game.GetCameraManager();
		Resource cameraResource = Resource.Load(CAMERA_PREFAB);
		if (!m_CameraManager || !cameraResource || !cameraResource.IsValid())
		{
			RetryActivation();
			return;
		}

		vector cameraTransform[4];
		BuildCameraTransform(cameraTransform);
		EntitySpawnParams spawnParams = new EntitySpawnParams();
		spawnParams.TransformMode = ETransformMode.WORLD;
		for (int axisIndex = 0; axisIndex < 4; axisIndex++)
			spawnParams.Transform[axisIndex] = cameraTransform[axisIndex];

		m_PreviousCamera = m_CameraManager.CurrentCamera();
		IEntity cameraEntity = game.SpawnEntityPrefabLocal(cameraResource,
			game.GetWorld(), spawnParams);
		m_Camera = SCR_ManualCamera.Cast(cameraEntity);
		if (!m_Camera)
		{
			if (cameraEntity)
				delete cameraEntity;
			RetryActivation();
			return;
		}

		m_Camera.SetInputEnabled(false);
		m_Camera.SetWorldTransform(cameraTransform);
		m_Camera.SetFOVDegree(m_fFieldOfView);
		m_Camera.SetFarPlane(m_fFarPlane);
		m_Camera.SetDirty(true);
		m_CameraManager.SetCamera(m_Camera);
		playerController.SetPossessedEntity(m_Camera);
		GetGame().GetCallqueue().CallLater(MaintainCamera, 250, true);
		PrintFormat("TW_PALETTE_EDITOR_CAMERA event=activated center=%1 height=%2 fov=%3 helperBody=offscreen input=disabled",
			m_Owner.GetOrigin(), m_fHeight, m_fFieldOfView);
	}

	protected void RetryActivation()
	{
		m_iActivationAttempts++;
		if (m_iActivationAttempts >= MAX_ACTIVATION_ATTEMPTS)
		{
			Print("TW_PALETTE_EDITOR_CAMERA event=activation_failed reason=timeout",
				LogLevel.ERROR);
			return;
		}
		GetGame().GetCallqueue().CallLater(ActivateCamera,
			RETRY_DELAY_MS, false);
	}

	protected void MaintainCamera()
	{
		if (!m_Camera || m_Camera.IsDeleted() || !m_Owner || !GetGame())
			return;
		vector cameraTransform[4];
		BuildCameraTransform(cameraTransform);
		m_Camera.SetWorldTransform(cameraTransform);
		m_Camera.SetDirty(true);
		if (m_CameraManager && m_CameraManager.CurrentCamera() != m_Camera)
			m_CameraManager.SetCamera(m_Camera);

		PlayerManager playerManager = GetGame().GetPlayerManager();
		SCR_PlayerController playerController;
		if (playerManager)
		{
			playerController = SCR_PlayerController.Cast(
				playerManager.GetPlayerController(1));
		}
		if (playerController && playerController.GetControlledEntity() != m_Camera)
			playerController.SetPossessedEntity(m_Camera);
	}

	protected void BuildCameraTransform(out vector cameraTransform[4])
	{
		vector target = m_Owner.GetOrigin();
		vector position = target + Vector(0, m_fHeight, 0);
		// A forward-vector roll reference avoids the singularity caused by using
		// vector.Up while looking exactly down the world's vertical axis.
		SCR_Math3D.LookAt(position, target, Vector(0, 0, 1), cameraTransform);
		cameraTransform[3] = position;
	}

	protected void ReleaseCamera()
	{
		if (!m_Camera)
			return;
		SCR_ManualCamera camera = m_Camera;
		m_Camera = null;

		PlayerManager playerManager;
		if (GetGame())
			playerManager = GetGame().GetPlayerManager();
		SCR_PlayerController playerController;
		if (playerManager)
		{
			playerController = SCR_PlayerController.Cast(
				playerManager.GetPlayerController(1));
		}
		if (playerController && playerController.GetControlledEntity() == camera)
			playerController.SetPossessedEntity(null);
		if (m_CameraManager && m_CameraManager.CurrentCamera() == camera
			&& m_PreviousCamera && !m_PreviousCamera.IsDeleted())
		{
			m_CameraManager.SetCamera(m_PreviousCamera);
		}
		if (!camera.IsDeleted())
			delete camera;
		m_PreviousCamera = null;
		m_CameraManager = null;
	}
}
