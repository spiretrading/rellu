#include <cstddef>
#include <filesystem>
#include <string>
#include <stdexcept>
#include <string_view>
#include <variant>
#include <vector>
#include <doctest/doctest.h>
#include <QCryptographicHash>
#include <QFile>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QString>
#include <QTemporaryDir>
#include "Rellu/Io/XdClipboard.hpp"
#include "Rellu/Model/Transaction.hpp"

using namespace Rellu;

namespace {
  const auto RECTANGLE = std::string_view(R"({"version":"1.5.0","children":[)"
    R"({"type":"shape","name":"R1","meta":{"ux":{"sourceGuid":)"
    R"("739758a6-709b-420d-b4ad-4ddeec8ed555","hasCustomName":true}},)"
    R"("transform":{"a":1,"b":0,"c":0,"d":1,"tx":50,"ty":60},"style":)"
    R"({"fill":{"type":"solid","color":{"mode":"RGB","value":{"r":255,)"
    R"("g":0,"b":0}}},"stroke":{"type":"solid","color":{"mode":"RGB",)"
    R"("value":{"r":0,"g":0,"b":0},"alpha":0},"width":1,"align":)"
    R"("inside"}},"shape":{"type":"rect","x":0,"y":0,"width":100,)"
    R"("height":80}}],"resources":{"gradients":{},"clipPaths":{},)"
    R"("patterns":{}},"artboards":{},"viewSource":{"x":50,"y":60,)"
    R"("width":100,"height":80},"meta":{"ux":{"artboardOffset":[{"x":50,)"
    R"("y":60}],"artboardId":[847],"groupItems":false,)"
    R"("isCloudDocument":false}}})");

  const auto ARTBOARD = std::string_view(R"({"version":"1.5.0","children":[)"
    R"({"type":"artboard","meta":{"ux":{"hasCustomName":true}},"style":)"
    R"({"fill":{"type":"solid","color":{"mode":"RGB","value":{"r":255,)"
    R"("g":255,"b":255}}}},"artboard":{"children":[{"type":"shape",)"
    R"("name":"R1","transform":{"a":1,"b":0,"c":0,"d":1,"tx":3050,)"
    R"("ty":3060},"style":{"fill":{"type":"solid","color":{"mode":"RGB",)"
    R"("value":{"r":0,"g":0,"b":255}}}},"shape":{"type":"rect","x":0,)"
    R"("y":0,"width":10,"height":20}}],"ref":"artboard1"}}],)"
    R"("resources":{"gradients":{},"clipPaths":{},"patterns":{}},)"
    R"("artboards":{"artboard1":{"width":400,"height":600,"name":"A",)"
    R"("x":3000,"y":3000}},"viewSource":{"x":3000,"y":3000,"width":400,)"
    R"("height":600},"meta":{"ux":{"groupItems":false}}})");

  const auto INSTANCE = std::string_view(R"({"version":"1.5.0","children":[)"
    R"({"type":"group","name":"Component 1 - 2","meta":{"ux":{)"
    R"("nameL10N":"SHAPE_COMPONENT","sourceGuid":)"
    R"("eefaccbc-2f8a-45b3-adf2-ee7ca06b4da7","symbolId":)"
    R"("c268a1cc-bcd1-44bf-840f-ab0a1b5693da","width":747,"height":575,)"
    R"("componentType":"componentNoBounds","symbolOnClipboard":true,)"
    R"("definitionModTime":1792605639514,"syncMap":{)"
    R"("a8fd85dd-7929-45d6-a888-f11113ef6f79":)"
    R"("ce7e9567-98d4-4162-b8bc-eafc0d0d8eda"}}},"transform":{"a":1,"b":0,)"
    R"("c":0,"d":1,"tx":253,"ty":181},"group":{"children":[{"type":)"
    R"("shape","name":"Rectangle 1","meta":{"ux":{"nameL10N":)"
    R"("SHAPE_RECTANGLE","sourceGuid":)"
    R"("ce7e9567-98d4-4162-b8bc-eafc0d0d8eda"}},"transform":{"a":1,"b":0,)"
    R"("c":0,"d":1,"tx":0,"ty":0},"style":{"fill":{"type":"solid",)"
    R"("color":{"mode":"RGB","value":{"r":255,"g":255,"b":255}}}},"shape":)"
    R"({"type":"rect","x":0,"y":0,"width":747,"height":575}}]}}],)"
    R"("resources":{"gradients":{},"clipPaths":{},"patterns":{},"meta":{)"
    R"("ux":{"symbols":[{"type":"group","name":"Component 1","meta":{"ux":)"
    R"({"nameL10N":"SHAPE_COMPONENT","symbolId":)"
    R"("c268a1cc-bcd1-44bf-840f-ab0a1b5693da","width":747,"height":575,)"
    R"("componentType":"componentNoBounds","symbolOnClipboard":true,)"
    R"("definitionModTime":1792605639514,"modTime":1792605639514}},"id":)"
    R"("7199f987-8e6d-44f1-b3de-9cbda06bd6ab","transform":{"a":1,"b":0,)"
    R"("c":0,"d":1,"tx":0,"ty":0},"group":{"children":[{"type":"shape",)"
    R"("name":"Rectangle 1","meta":{"ux":{"nameL10N":"SHAPE_RECTANGLE"}},)"
    R"("id":"a8fd85dd-7929-45d6-a888-f11113ef6f79","transform":{"a":1,)"
    R"("b":0,"c":0,"d":1,"tx":0,"ty":0},"style":{"fill":{"type":"solid",)"
    R"("color":{"mode":"RGB","value":{"r":255,"g":255,"b":255}}}},"shape":)"
    R"({"type":"rect","x":0,"y":0,"width":747,"height":575}}]}}]}}},)"
    R"("artboards":{},"viewSource":{"x":253,"y":181,"width":747,)"
    R"("height":575},"meta":{"ux":{"artboardOffset":[{"x":253,"y":181}],)"
    R"("artboardId":[815],"groupItems":false}}})");

  const auto MASKED = std::string_view(R"({"version":"1.5.0","children":[)"
    R"({"type":"group","name":"viewport","meta":{"ux":{"sourceGuid":)"
    R"("0c3ce440-77ef-48a9-a84d-902cdad96a53","hasCustomName":true}},)"
    R"("transform":{"a":1,"b":0,"c":0,"d":1,"tx":10,"ty":20},"style":{)"
    R"("clipPath":{"ref":"clippath1"}},"group":{"children":[{"type":)"
    R"("group","name":"cells","meta":{"ux":{"sourceGuid":)"
    R"("9c96d086-6a50-4b08-89dc-f0a356993e45","hasCustomName":true,)"
    R"("repeatGrid":{"width":702,"height":520,"paddingX":40,"paddingY":-1,)"
    R"("cellWidth":128,"cellHeight":33,"columns":1,"rows":1}}},)"
    R"("transform":{"a":1,"b":0,"c":0,"d":1,"tx":18,"ty":18},"style":{)"
    R"("clipPath":{"ref":"clippath2"}},"group":{"children":[{"type":)"
    R"("group","meta":{"ux":{"sourceGuid":)"
    R"("3328e803-c31e-4847-9012-a90f2252f928","disableNaming":true}},)"
    R"("transform":{"a":1,"b":0,"c":0,"d":1,"tx":0,"ty":0},"group":{)"
    R"("children":[{"type":"shape","name":"Cell","meta":{"ux":{)"
    R"("sourceGuid":"95d6983d-406e-4269-8b53-f111c4150244",)"
    R"("hasCustomName":true}},"transform":{"a":1,"b":0,"c":0,"d":1,)"
    R"("tx":0,"ty":0},"style":{"fill":{"type":"gradient","gradient":{)"
    R"("ref":"gradient1","x1":0.5,"y1":0,"x2":0.5,"y2":1,"units":)"
    R"("objectBoundingBox"}}},"shape":{"type":"rect","x":0,"y":0,"width":)"
    R"(128,"height":33}}]}}]}}]}}],"resources":{"gradients":{"gradient1":)"
    R"({"type":"linear","stops":[{"offset":0,"color":{"mode":"RGB",)"
    R"("value":{"r":86,"g":206,"b":45}}},{"offset":1,"color":{"mode":)"
    R"("RGB","value":{"r":9,"g":142,"b":4}}}]}},"clipPaths":{"clippath1":)"
    R"({"children":[{"type":"shape","name":"Box","meta":{"ux":{)"
    R"("sourceGuid":"b1af0b93-49b3-4a91-a7b6-d0e5926b37aa",)"
    R"("hasCustomName":true}},"transform":{"a":1,"b":0,"c":0,"d":1,"tx":0,)"
    R"("ty":0},"style":{"fill":{"type":"none","color":{"mode":"RGB",)"
    R"("value":{"r":255,"g":255,"b":255}}}},"shape":{"type":"rect","x":0,)"
    R"("y":0,"width":720,"height":538}}],"type":"clipPath"},"clippath2":{)"
    R"("children":[{"type":"shape","shape":{"type":"rect","x":0,"y":0,)"
    R"("width":702,"height":520}}],"type":"clipPath"}},"patterns":{}},)"
    R"("artboards":{},"viewSource":{"x":10,"y":20,"width":720,"height":)"
    R"(538},"meta":{"ux":{"artboardOffset":[null],"artboardId":[null],)"
    R"("groupItems":false}}})");

  QJsonObject decode(const QByteArray& data) {
    auto text = QString::fromUtf16(
      reinterpret_cast<const char16_t*>(data.constData()), data.size() / 2);
    text.chop(1);
    return QJsonDocument::fromJson(text.toUtf8()).object();
  }

  QJsonObject get_ux(const QJsonValue& node) {
    return node.toObject().value("meta").toObject().value("ux").toObject();
  }

  QByteArray encode(std::string_view json) {
    auto text = QString::fromUtf8(json.data(),
      static_cast<qsizetype>(json.size()));
    text.append(QChar(0));
    return QByteArray(reinterpret_cast<const char*>(text.utf16()),
      text.size() * static_cast<qsizetype>(sizeof(char16_t)));
  }
}

TEST_SUITE("XdClipboard") {
  TEST_CASE("read") {
    auto document = Document();
    auto content = read_xd_clipboard(encode(RECTANGLE), document);
    REQUIRE(document.get_canvas().size() == 1);
    auto& node = document.get(document.get_canvas().front());
    REQUIRE(node.m_header.m_name == "R1");
    REQUIRE(node.m_header.m_transform == make_translation(50, 60));
    REQUIRE(node.get_shape());
    REQUIRE(content.m_offsets.size() == 1);
    REQUIRE(content.m_offsets.front() == Point(50, 60));
    REQUIRE(content.m_bounds == Rect(50, 60, 100, 80));
  }

  TEST_CASE("read_artboard") {
    auto document = Document();
    auto content = read_xd_clipboard(encode(ARTBOARD), document);
    REQUIRE(content.m_offsets.empty());
    REQUIRE(document.get_canvas().size() == 1);
    auto& node = document.get(document.get_canvas().front());
    REQUIRE(node.m_header.m_name == "A");
    REQUIRE(node.get_artboard()->m_frame == Rect(3000, 3000, 400, 600));
    REQUIRE(node.m_children.size() == 1);
    REQUIRE(document.get(node.m_children.front()).m_header.m_transform ==
      make_translation(50, 60));
  }

  TEST_CASE("read_component") {
    auto document = Document();
    read_xd_clipboard(encode(INSTANCE), document);
    REQUIRE(document.get_canvas().size() == 1);
    auto& node = document.get(document.get_canvas().front());
    auto& instance = *node.get_group()->m_component_instance;
    auto& components = document.get_resources().m_components;
    REQUIRE(components.contains(instance.m_component));
    auto& master = components.at(instance.m_component).m_master;
    REQUIRE(master ==
      *parse_node_id("7199f987-8e6d-44f1-b3de-9cbda06bd6ab"));
    auto child = *parse_node_id("ce7e9567-98d4-4162-b8bc-eafc0d0d8eda");
    REQUIRE(node.m_children == std::vector<NodeId>({child}));
    REQUIRE(instance.m_sync_map.at(child) ==
      *parse_node_id("a8fd85dd-7929-45d6-a888-f11113ef6f79"));
  }

  TEST_CASE("write_component_and_image") {
    auto document = Document();
    auto transaction = Transaction(document);
    auto image = ImageResource();
    image.m_id = generate_node_id();
    image.m_media_type = "image/png";
    image.m_data = Shared(std::vector<std::byte>({std::byte(7)}));
    transaction.add_image(image);
    auto master_header = NodeHeader();
    master_header.m_id = generate_node_id();
    auto master = transaction.insert_root(master_header, Group());
    auto shape = Shape();
    shape.m_geometry = RectangleShape(Rect(0, 0, 10, 10));
    auto fill = ImageFill();
    fill.m_image = image.m_id;
    fill.m_size = Size(1, 1);
    shape.m_style.m_fill = fill;
    auto shape_header = NodeHeader();
    shape_header.m_id = generate_node_id();
    auto master_shape = transaction.append(master, shape_header, shape);
    auto component = Component();
    component.m_master = master;
    component.m_size = Size(10, 10);
    auto id = transaction.add_component(component);
    auto group = Group();
    group.m_component_instance = ComponentInstance(id, StateId(),
      Size(10, 10));
    auto instance_header = NodeHeader();
    instance_header.m_id = generate_node_id();
    auto instance = transaction.append(NodeId(), instance_header, group);
    auto copy_header = NodeHeader();
    copy_header.m_id = generate_node_id();
    auto copy = transaction.append(instance, copy_header, shape);
    auto instance_group = *document.get(instance).get_group();
    instance_group.m_component_instance->m_sync_map.emplace(
      copy, master_shape);
    transaction.replace_payload(instance, instance_group);
    transaction.commit();
    auto directory = QTemporaryDir();
    REQUIRE(directory.isValid());
    auto json = decode(write_xd_clipboard(document,
      {XdClipboardItem(instance, Matrix(), std::nullopt)},
      Rect(0, 0, 10, 10), {},
      std::filesystem::path(directory.path().toStdU16String()),
      XdClipboardSource("9a6d0034-4db4-40c2-b0b5-841af2118dbc",
        "C:\\Designs\\Source.xd")));
    auto ux = get_ux(json);
    REQUIRE(ux.value("docId").toString() ==
      "9a6d0034-4db4-40c2-b0b5-841af2118dbc");
    REQUIRE(ux.value("docPath").toString() == "C:\\Designs\\Source.xd");
    REQUIRE(ux.value("isCloudDocument") == QJsonValue(false));
    auto node = json.value("children").toArray().at(0).toObject();
    REQUIRE(!node.contains("id"));
    REQUIRE(get_ux(node).value("sourceGuid").toString().toStdString() ==
      to_string(instance));
    REQUIRE(get_ux(node).value("symbolOnClipboard").toBool());
    auto symbols = get_ux(json.value("resources")).value("symbols").toArray();
    REQUIRE(symbols.size() == 1);
    REQUIRE(symbols.at(0).toObject().value("id").toString().toStdString() ==
      to_string(master));
    REQUIRE(get_ux(symbols.at(0)).value("symbolOnClipboard").toBool());
    REQUIRE(get_ux(symbols.at(0)).value("linkedElementRef").toString() ==
      "data:text/plain;path=C%3A%5CDesigns%5CSource.xd;relativePath=,");
    auto pattern = symbols.at(0).toObject().value("group").toObject().value(
      "children").toArray().at(0).toObject().value("style").toObject().
      value("fill").toObject().value("pattern").toObject();
    auto file = QFile(pattern.value("href").toString());
    REQUIRE(file.open(QIODevice::ReadOnly));
    REQUIRE(file.readAll() == QByteArray(1, 7));
    auto copied = node.value("group").toObject().value("children").toArray().
      at(0).toObject().value("style").toObject().value("fill").toObject().
      value("pattern").toObject();
    REQUIRE(copied.value("href") == pattern.value("href"));
  }

  TEST_CASE("invalid") {
    auto document = Document();
    REQUIRE_THROWS_AS(read_xd_clipboard(encode("[1, 2]"), document),
      std::invalid_argument);
    REQUIRE_THROWS_AS(read_xd_clipboard(QByteArray("text"), document),
      std::invalid_argument);
  }

  TEST_CASE("round_trip") {
    auto document = Document();
    auto transaction = Transaction(document);
    auto artboard = Artboard();
    artboard.m_frame = Rect(100, 50, 300, 200);
    auto board = transaction.append(NodeId(), NodeHeader(), artboard);
    auto header = NodeHeader();
    header.m_name = "Box";
    header.m_has_custom_name = true;
    header.m_transform = make_translation(10, 20);
    auto shape = Shape();
    shape.m_geometry = RectangleShape(Rect(0, 0, 30, 40));
    shape.m_style.m_fill = SolidFill(make_color(1, 2, 3));
    auto box = transaction.append(board, header, shape);
    transaction.commit();
    auto data = write_xd_clipboard(document, {XdClipboardItem(box,
      make_translation(110, 70), Point(10, 20))}, Rect(110, 70, 30, 40));
    REQUIRE(data.endsWith(QByteArray(2, '\0')));
    REQUIRE(!get_ux(decode(data)).contains("docId"));
    REQUIRE(!get_ux(decode(data).value("children").toArray().at(0)).contains(
      "localTransform"));
    auto copy = Document();
    auto content = read_xd_clipboard(data, copy);
    REQUIRE(content.m_offsets.front() == Point(10, 20));
    REQUIRE(content.m_bounds == Rect(110, 70, 30, 40));
    auto& node = copy.get(copy.get_canvas().front());
    REQUIRE(node.m_header.m_name == "Box");
    REQUIRE(node.m_header.m_transform == make_translation(110, 70));
    REQUIRE(node.get_shape()->m_geometry == shape.m_geometry);
    REQUIRE(node.get_shape()->m_style.m_fill == shape.m_style.m_fill);
  }

  TEST_CASE("read_resource_references") {
    auto document = Document();
    read_xd_clipboard(encode(MASKED), document);
    REQUIRE(document.get_canvas().size() == 1);
    auto& viewport = document.get(document.get_canvas().front());
    auto& mask = viewport.get_group()->m_mask;
    REQUIRE(mask);
    REQUIRE(mask->m_shapes.size() == 1);
    REQUIRE(mask->m_shapes.front().m_geometry ==
      ShapeGeometry(RectangleShape(Rect(0, 0, 720, 538))));
    auto& cells = document.get(viewport.m_children.front());
    REQUIRE(cells.get_group()->m_repeat_grid);
    REQUIRE(!cells.get_group()->m_mask);
    auto& cell = document.get(document.get(cells.m_children.front()).
      m_children.front());
    auto fill = std::get_if<GradientFill>(&cell.get_shape()->m_style.m_fill);
    REQUIRE(fill);
    REQUIRE(fill->m_geometry ==
      GradientGeometry(LinearGradient(Point(0.5, 0), Point(0.5, 1))));
    REQUIRE(fill->m_stops == std::vector<GradientStop>({
      GradientStop(0, make_color(86, 206, 45)),
      GradientStop(1, make_color(9, 142, 4))}));
  }

  TEST_CASE("read_embedded_image") {
    auto image = QByteArray("embedded image");
    auto uid = QString::fromLatin1(
      QCryptographicHash::hash(image, QCryptographicHash::Md5).toHex());
    auto json = QString(R"({"version":"1.5.0","children":[{"type":"shape",)"
      R"("name":"Logo","meta":{"ux":{"sourceGuid":)"
      R"("5c6f2d43-7d8e-4e5b-9a3f-0c1d2e3f4a5b"}},"transform":{"a":1,"b":0,)"
      R"("c":0,"d":1,"tx":0,"ty":0},"style":{"fill":{"type":"pattern",)"
      R"("pattern":{"width":536,"height":200,"meta":{"ux":{"scaleBehavior":)"
      R"("fill","uid":"%1"}},"href":"/Users/missing/logo.png"}}},"shape":{)"
      R"("type":"rect","x":0,"y":0,"width":134,"height":50}}],"resources":{)"
      R"("gradients":{},"clipPaths":{},"patterns":{}},"artboards":{},)"
      R"("meta":{"ux":{"groupItems":false}}})").arg(uid).toStdString();
    auto missing = Document();
    read_xd_clipboard(encode(json), missing);
    REQUIRE(missing.get_resources().m_images.empty());
    auto document = Document();
    read_xd_clipboard(encode(json), document,
      {QByteArray("other image"), image});
    auto& images = document.get_resources().m_images;
    REQUIRE(images.size() == 1);
    auto& data = *images.begin()->second.m_data;
    REQUIRE(QByteArray(reinterpret_cast<const char*>(data.data()),
      static_cast<qsizetype>(data.size())) == image);
  }

  TEST_CASE("write_artboard") {
    auto document = Document();
    auto transaction = Transaction(document);
    auto artboard = Artboard();
    artboard.m_frame = Rect(100, 50, 300, 200);
    auto header = NodeHeader();
    header.m_name = "Board";
    header.m_has_custom_name = true;
    auto board = transaction.append(NodeId(), header, artboard);
    auto shape = Shape();
    shape.m_geometry = RectangleShape(Rect(0, 0, 30, 40));
    auto box = transaction.append(board, NodeHeader(), shape);
    transaction.add_interaction(Interaction(NodeId(), box, TapTrigger(),
      ArtboardTransition(board)));
    transaction.commit();
    auto json = decode(write_xd_clipboard(document,
      {XdClipboardItem(board, Matrix(), std::nullopt)},
      Rect(100, 50, 300, 200)));
    auto node = json.value("children").toArray().at(0).toObject();
    REQUIRE(!node.contains("id"));
    REQUIRE(!get_ux(node).contains("sourceGuid"));
    REQUIRE(get_ux(node).value("isDestination").toBool());
    auto body = node.value("artboard").toObject();
    REQUIRE(body.value("ref").toString() == "artboard1");
    REQUIRE(!body.contains("meta"));
    auto frame =
      json.value("artboards").toObject().value("artboard1").toObject();
    REQUIRE(frame.value("name").toString() == "Board");
    REQUIRE(frame.value("x").toDouble() == 100);
    auto child = body.value("children").toArray().at(0).toObject();
    REQUIRE(get_ux(child).contains("localTransform"));
    REQUIRE(!get_ux(child).contains("isDestination"));
    auto copy = Document();
    read_xd_clipboard(write_xd_clipboard(document,
      {XdClipboardItem(board, Matrix(), std::nullopt)},
      Rect(100, 50, 300, 200)), copy);
    auto& pasted = copy.get(copy.get_canvas().front());
    REQUIRE(pasted.get_artboard()->m_frame == Rect(100, 50, 300, 200));
    REQUIRE(pasted.m_children.size() == 1);
  }
}
