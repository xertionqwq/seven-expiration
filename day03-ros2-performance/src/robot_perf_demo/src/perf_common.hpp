#pragma once

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <mutex>
#include <string>
#include <thread>
#include <unordered_map>
#include <vector>

#include <rclcpp/rclcpp.hpp>

namespace robot_perf {

// 根据参数构造标准 DDS QoS：KeepLast(depth) + Reliable/BestEffort + Volatile
inline rclcpp::QoS make_qos(
    const std::string& reliability,
    int64_t depth,
    const rclcpp::Logger& logger,
    std::string* normalized_reliability = nullptr) {
  const size_t safe_depth = static_cast<size_t>(std::max<int64_t>(1, depth));
  rclcpp::QoS qos{rclcpp::KeepLast(safe_depth)};
  qos.durability_volatile();

  if (reliability == "best_effort") {
    qos.best_effort();
    if (normalized_reliability != nullptr) {
      *normalized_reliability = "best_effort";
    }
  } else {
    if (reliability != "reliable") {
      RCLCPP_WARN(
          logger,
          "Unknown reliability '%s', falling back to 'reliable'",
          reliability.c_str());
    }
    qos.reliable();
    if (normalized_reliability != nullptr) {
      *normalized_reliability = "reliable";
    }
  }
  return qos;
}

// 显式小端写入 8 字节序号，避免未对齐强转 UB
inline void encode_seq(std::vector<uint8_t>& buf, uint64_t seq) {
  if (buf.size() < 8) {
    return;
  }
  for (size_t i = 0; i < 8; ++i) {
    buf[i] = static_cast<uint8_t>((seq >> (i * 8U)) & 0xFFU);
  }
}

// 显式小端读取 8 字节序号
inline bool decode_seq(const std::vector<uint8_t>& buf, uint64_t& seq_out) {
  if (buf.size() < 8) {
    return false;
  }
  uint64_t value = 0;
  for (size_t i = 0; i < 8; ++i) {
    value |= static_cast<uint64_t>(buf[i]) << (i * 8U);
  }
  seq_out = value;
  return true;
}

// 给每条实际执行过回调的 C++ 线程分配稳定短标签 T1/T2/T3...，便于日志一眼判别是否跨线程并行
inline std::string short_thread_label(std::thread::id id) {
  static std::mutex mu;
  static std::unordered_map<std::thread::id, int> labels;
  static int next_id = 1;

  std::lock_guard<std::mutex> lock(mu);
  auto it = labels.find(id);
  if (it == labels.end()) {
    const int assigned = next_id++;
    labels.emplace(id, assigned);
    return "T" + std::to_string(assigned);
  }
  return "T" + std::to_string(it->second);
}

}  // namespace robot_perf
