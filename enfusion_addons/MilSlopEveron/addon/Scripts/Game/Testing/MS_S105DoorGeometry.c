class MS_S105DoorGeometry
{
	protected static const ref array<string> HANDLES = {"v_door_L01_handle", "v_door_R01_handle", "v_door_L02_handle", "v_door_R02_handle"};

	// Vehicle-space endpoints measured with each stock door fully open and reclosed.
	static int Read(IEntity car, out int intermediate)
	{
		intermediate = 0;
		Animation animation = car.GetAnimation();
		if (!animation)
		{
			PrintFormat("MS_S105_DOOR_GEOMETRY no animation on %1", car);
			return -1;
		}
		int open;
		foreach (int index, string handle : HANDLES)
		{
			TNodeId bone = animation.GetBoneIndex(handle);
			vector pose[4];
			bool found = animation.GetBoneMatrix(bone, pose);
			if (bone == -1 || !found)
			{
				PrintFormat("MS_S105_DOOR_GEOMETRY missing handle=%1 bone=%2 matrix=%3 entity=%4", handle, bone, found, car);
				return -1;
			}
			vector handlePos = pose[3];
			if (index == 0 || index == 2) handlePos[0] = -handlePos[0];
			vector closedPos = "0.782 0.860 -0.929";
			vector openPos = "1.474 0.873 -0.478";
			if (index < 2)
			{
				closedPos = "0.808 0.857 0.001";
				openPos = "1.531 0.849 0.508";
			}
			if (vector.DistanceSq(handlePos, openPos) <= 0.03 * 0.03) open |= 1 << index;
			else if (vector.DistanceSq(handlePos, closedPos) > 0.03 * 0.03) intermediate |= 1 << index;
		}
		return open;
	}
}
