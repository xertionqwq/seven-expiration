cmake_minimum_required(VERSION 3.16)
project(robot_perf_demo)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)

if(CMAKE_COMPILER_IS_GNUCXX OR CMAKE_CXX_COMPILER_ID MATCHES "Clang")
  add_compile_options(-Wall -Wextra -Wpedantic)
endif()

find_package(ament_cmake REQUIRED)
find_package(rclcpp REQUIRED)
find_package(sensor_msgs REQUIRED)

# ROS 2 Lyrical 使用现代 CMake 目标链接（不再使用已废弃的 ament_target_dependencies）
add_executable(perf_publisher_node src/perf_publisher_node.cpp)
target_link_libraries(perf_publisher_node PRIVATE
  rclcpp::rclcpp
  ${sensor_msgs_TARGETS}
)

add_executable(perf_subscriber_node src/perf_subscriber_node.cpp)
target_link_libraries(perf_subscriber_node PRIVATE
  rclcpp::rclcpp
  ${sensor_msgs_TARGETS}
)

install(TARGETS
  perf_publisher_node
  perf_subscriber_node
  DESTINATION lib/${PROJECT_NAME}
)

ament_package()
