cmake_minimum_required(VERSION 3.16)
project(robot_sensor_demo)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)

if(CMAKE_COMPILER_IS_GNUCXX OR CMAKE_CXX_COMPILER_ID MATCHES "Clang")
  add_compile_options(-Wall -Wextra -Wpedantic)
endif()

find_package(ament_cmake REQUIRED)
find_package(rclcpp REQUIRED)
find_package(sensor_msgs REQUIRED)
find_package(nav_msgs REQUIRED)

# ROS 2 Lyrical 已废弃旧宏 ament_target_dependencies()，直接使用标准现代 CMake 目标链接
add_executable(imu_publisher_node src/imu_publisher_node.cpp)
target_link_libraries(imu_publisher_node PRIVATE
  rclcpp::rclcpp
  ${sensor_msgs_TARGETS}
)

add_executable(odom_publisher_node src/odom_publisher_node.cpp)
target_link_libraries(odom_publisher_node PRIVATE
  rclcpp::rclcpp
  ${nav_msgs_TARGETS}
)

add_executable(sensor_monitor_node src/sensor_monitor_node.cpp)
target_link_libraries(sensor_monitor_node PRIVATE
  rclcpp::rclcpp
  ${sensor_msgs_TARGETS}
  ${nav_msgs_TARGETS}
)

install(TARGETS
  imu_publisher_node
  odom_publisher_node
  sensor_monitor_node
  DESTINATION lib/${PROJECT_NAME}
)

ament_package()
