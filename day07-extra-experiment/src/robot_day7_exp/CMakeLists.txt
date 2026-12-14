cmake_minimum_required(VERSION 3.16)
project(robot_day7_exp)

if(CMAKE_COMPILER_IS_GNUCXX OR CMAKE_CXX_COMPILER_ID MATCHES "Clang")
  add_compile_options(-Wall -Wextra -Wpedantic)
endif()

find_package(ament_cmake REQUIRED)
find_package(rclcpp REQUIRED)
find_package(std_msgs REQUIRED)

add_executable(intra_zero_copy_bench src/intra_zero_copy_bench.cpp)
target_compile_features(intra_zero_copy_bench PUBLIC cxx_std_17)
target_link_libraries(intra_zero_copy_bench
  rclcpp::rclcpp
  ${std_msgs_TARGETS}
)

install(TARGETS intra_zero_copy_bench
  DESTINATION lib/${PROJECT_NAME}
)

ament_package()
