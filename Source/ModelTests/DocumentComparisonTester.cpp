#include <array>
#include <utility>
#include <cstdint>
#include <string>
#include <doctest/doctest.h>
#include "Rellu/Model/DocumentComparison.hpp"
#include "Rellu/Model/Transaction.hpp"

using namespace Rellu;

namespace {
  NodeId make_id(std::uint8_t value) {
    auto bytes = std::array<std::uint8_t, NodeId::SIZE>();
    bytes[0] = 0x5A;
    bytes[NodeId::SIZE - 1] = value;
    return NodeId(bytes);
  }

  NodeHeader make_header(std::uint8_t id, std::string name) {
    auto header = NodeHeader();
    header.m_id = make_id(id);
    header.m_name = std::move(name);
    return header;
  }

  void build(Document& document, std::string name = "Shape",
      double width = 10) {
    auto transaction = Transaction(document);
    auto artboard = transaction.append(NodeId(), make_header(1, "Artboard"),
      Artboard(Rect(0, 0, 100, 100)));
    transaction.append(artboard, make_header(2, name), Shape(RectangleShape(
      Rect(0, 0, width, 10), CornerRadii(0, 0, 0, 0)), Style()));
    transaction.add_swatch(
      ColorSwatch(make_id(3), "Swatch", make_color(1, 2, 3)));
    transaction.commit();
  }

  bool contains(const std::vector<std::string>& differences,
      const std::string& text) {
    for(auto& difference : differences) {
      if(difference.find(text) != std::string::npos) {
        return true;
      }
    }
    return false;
  }
}

TEST_SUITE("DocumentComparison") {
  TEST_CASE("equal_documents") {
    auto left = Document();
    build(left);
    auto right = Document();
    build(right);
    REQUIRE(find_differences(left, right).empty());
    REQUIRE(is_equal(left, right));
    REQUIRE(is_equal(Document(), Document()));
  }

  TEST_CASE("flow_order") {
    auto left = Document();
    build(left);
    auto right = Document();
    build(right);
    auto add_flows = [] (Document& document, bool is_reversed) {
      auto transaction = Transaction(document);
      auto other = transaction.append(NodeId(), make_header(4, "Other"),
        Artboard(Rect(200, 0, 100, 100)));
      auto flows = std::vector<Flow>({Flow(make_id(1), "Flow 1"),
        Flow(other, "Flow 2")});
      if(is_reversed) {
        std::swap(flows[0], flows[1]);
      }
      transaction.set_flows(std::move(flows));
      transaction.commit();
    };
    add_flows(left, false);
    add_flows(right, true);
    REQUIRE(find_differences(left, right).empty());
    auto transaction = Transaction(right);
    transaction.set_flows(std::vector<Flow>({Flow(make_id(1), "Flow 1"),
      Flow(make_id(4), "Renamed")}));
    transaction.commit();
    REQUIRE(contains(find_differences(left, right), "flows differ"));
  }

  TEST_CASE("override_order") {
    auto left = Overrides();
    auto first = generate_node_id();
    auto second = generate_node_id();
    left.m_added = {first, second};
    left.m_removed = {second, first};
    auto right = left;
    std::swap(right.m_added[0], right.m_added[1]);
    std::swap(right.m_removed[0], right.m_removed[1]);
    REQUIRE(left == right);
    right.m_added.pop_back();
    REQUIRE(left != right);
  }

  TEST_CASE("header_difference") {
    auto left = Document();
    build(left);
    auto right = Document();
    build(right, "Renamed");
    auto differences = find_differences(left, right);
    REQUIRE(differences.size() == 1);
    REQUIRE(differences.front() ==
      "node " + to_string(make_id(2)) + ": name differs");
    REQUIRE(!is_equal(left, right));
  }

  TEST_CASE("payload_difference") {
    auto left = Document();
    build(left);
    auto right = Document();
    build(right, "Shape", 20);
    auto differences = find_differences(left, right);
    REQUIRE(differences.size() == 1);
    REQUIRE(contains(differences, "geometry differs"));
  }

  TEST_CASE("missing_node") {
    auto left = Document();
    build(left);
    auto right = Document();
    build(right);
    {
      auto transaction = Transaction(right);
      transaction.remove(make_id(2));
      transaction.commit();
    }
    auto differences = find_differences(left, right);
    REQUIRE(contains(differences, "only in the first document"));
    REQUIRE(contains(differences, "children differs"));
    auto reverse = find_differences(right, left);
    REQUIRE(contains(reverse, "only in the second document"));
  }

  TEST_CASE("resource_difference") {
    auto left = Document();
    build(left);
    auto right = Document();
    build(right);
    {
      auto transaction = Transaction(right);
      transaction.replace_swatch(
        ColorSwatch(make_id(3), "Swatch", make_color(9, 9, 9)));
      transaction.set_home_artboard(make_id(1));
      transaction.commit();
    }
    auto differences = find_differences(left, right);
    REQUIRE(differences.size() == 2);
    REQUIRE(contains(differences, "swatch 0"));
    REQUIRE(contains(differences, "home artboard differs"));
  }

  TEST_CASE("opaque_difference") {
    auto left = Document();
    build(left);
    auto right = Document();
    build(right);
    {
      auto transaction = Transaction(right);
      auto header = right.get(make_id(2)).m_header;
      header.m_opaque = OpaqueData(std::string("kept"));
      transaction.replace_header(header);
      transaction.commit();
    }
    right.set_opaque(OpaqueData(std::string("package")));
    auto differences = find_differences(left, right);
    REQUIRE(differences.size() == 2);
    REQUIRE(differences.front() ==
      "node " + to_string(make_id(2)) + ": opaque data differs");
    REQUIRE(differences.back() == "document opaque data differs");
  }

  TEST_CASE("limit") {
    auto left = Document();
    build(left);
    auto right = Document();
    REQUIRE(find_differences(left, right, 2).size() == 2);
    REQUIRE(find_differences(left, right).size() > 2);
  }
}
