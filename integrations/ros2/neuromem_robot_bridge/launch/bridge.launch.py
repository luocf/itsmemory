"""Launch NeuroMem ROS 2 embodiment bridge."""

from launch import LaunchDescription
from launch.actions import DeclareLaunchArgument
from launch.substitutions import LaunchConfiguration
from launch_ros.actions import Node


def generate_launch_description() -> LaunchDescription:
    return LaunchDescription(
        [
            DeclareLaunchArgument("endpoint", default_value="127.0.0.1:50051"),
            DeclareLaunchArgument("home", default_value="home_demo"),
            DeclareLaunchArgument("robot", default_value="robot_sim_01"),
            DeclareLaunchArgument("hz", default_value="2.0"),
            DeclareLaunchArgument("dry_run", default_value="false"),
            Node(
                package="neuromem_robot_bridge",
                executable="bridge_node",
                name="neuromem_robot_bridge",
                output="screen",
                arguments=[
                    "--endpoint",
                    LaunchConfiguration("endpoint"),
                    "--home",
                    LaunchConfiguration("home"),
                    "--robot",
                    LaunchConfiguration("robot"),
                    "--hz",
                    LaunchConfiguration("hz"),
                ],
            ),
        ]
    )
