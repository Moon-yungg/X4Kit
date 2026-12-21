// the schema check: what the game's script schemas use of XML Schema, and what it must refuse
#include "check.h"
#include "x4/schema.h"

namespace {

x4::Schema schema(const char* text) {
    return x4::Schema({std::shared_ptr<const pugi::xml_document>(x4::parse_xml(std::string_view(text), "xsd"))});
}
std::vector<x4::SchemaProblem> validate(const x4::Schema& s, const char* text) {
    auto d = x4::parse_xml(std::string_view(text), "xml");
    return s.validate(d->document_element());
}

const char* kSchema = R"~(<xs:schema xmlns:xs="http://www.w3.org/2001/XMLSchema">
<xs:simpleType name="expression"><xs:restriction base="xs:string">
  <xs:pattern value=" *([A-Za-z0-9_$@+\-({\[]|(#?'([^'\\]|\\.)*'))([A-Za-z0-9_$!?@=&lt;&gt;,.+\-*/%\^(){}\[\] ]|(#?'([^'\\]|\\.)*'))*"/></xs:restriction></xs:simpleType>
<xs:simpleType name="boolean"><xs:restriction base="xs:boolean"/></xs:simpleType>
<xs:simpleType name="flag"><xs:union memberTypes="boolean expression"/></xs:simpleType>
<xs:simpleType name="kind"><xs:restriction base="xs:string"><xs:enumeration value="a"/><xs:enumeration value="b"/></xs:restriction></xs:simpleType>
<xs:attributeGroup name="common"><xs:attribute name="comment" type="xs:string"/></xs:attributeGroup>
<xs:group name="actions"><xs:choice minOccurs="0" maxOccurs="unbounded">
  <xs:element name="say"><xs:complexType><xs:attribute name="text" type="expression" use="required"/><xs:attributeGroup ref="common"/></xs:complexType></xs:element>
  <xs:element name="set"><xs:complexType><xs:attribute name="kind" type="kind"/><xs:attribute name="on" type="boolean"/></xs:complexType></xs:element>
  <xs:sequence><xs:element name="if"><xs:complexType><xs:group ref="actions"/><xs:attribute name="value" type="expression" use="required"/></xs:complexType></xs:element>
    <xs:element name="else" minOccurs="0"><xs:complexType><xs:group ref="actions"/></xs:complexType></xs:element></xs:sequence>
</xs:choice></xs:group>
<xs:complexType name="base"><xs:sequence><xs:element name="first" type="xs:integer" minOccurs="0"/></xs:sequence><xs:attribute name="id" type="xs:string"/></xs:complexType>
<xs:complexType name="more"><xs:complexContent><xs:extension base="base"><xs:all><xs:element name="x" minOccurs="0"/><xs:element name="y"/></xs:all></xs:extension></xs:complexContent></xs:complexType>
<xs:element name="script"><xs:complexType><xs:sequence>
  <xs:element name="wait" minOccurs="0"><xs:complexType/></xs:element>
  <xs:sequence minOccurs="0" maxOccurs="unbounded"><xs:element name="do"><xs:complexType><xs:group ref="actions"/></xs:complexType></xs:element></xs:sequence>
  <xs:element name="more" type="more" minOccurs="0"/>
</xs:sequence></xs:complexType></xs:element>
</xs:schema>)~";

}  // namespace

TEST(schema_accepts_what_fits) {
    auto s = schema(kSchema);
    CHECK(validate(s, "<script/>").empty());
    CHECK(validate(s, "<script><wait/><do><say text=\"'It\\'s ' + $x\" comment='1'/><if value='$a ge 5'><set kind='a' on='true'/></if><else/><say text='{1,2}'/></do><do/>"
                      "<more id='q'><first>5</first><y/><x/></more></script>").empty());
}

TEST(schema_refuses_what_does_not) {
    auto s = schema(kSchema);
    auto message = [&](const char* xml) {
        auto p = validate(s, xml);
        return p.size() == 1 ? p[0].message : std::to_string(p.size()) + " problems";
    };
    CHECK_EQ(message("<script><do/><wait/></script>"), std::string("<wait> cannot stand there after <do>"));
    CHECK_EQ(message("<script><do><else/></do></script>"), std::string("<else> cannot stand there"));
    CHECK_EQ(message("<script><do><shout/></do></script>"), std::string("<shout> cannot stand there"));
    CHECK_EQ(message("<script><do><say/></do></script>"), std::string("lacks the attribute \"text\""));
    CHECK_EQ(message("<script><do><say text='1' loud='1'/></do></script>"), std::string("has no attribute \"loud\""));
    CHECK_EQ(message("<script><do><say text=\"'open\"/></do></script>"), std::string("text=\"'open\" is not allowed there"));
    CHECK_EQ(message("<script><do><set kind='c'/></do></script>"), std::string("kind=\"c\" is not allowed there"));
    CHECK_EQ(message("<script><do><set on='maybe'/></do></script>"), std::string("on=\"maybe\" is not allowed there"));
    CHECK_EQ(message("<script><more><x/></more></script>"), std::string("something is missing in it"));  // y
    CHECK_EQ(message("<script><more><first>five</first><y/></more></script>"), std::string("its text has not the form the schema asks for"));
    CHECK_EQ(message("<other/>"), std::string("is no element of this schema"));
    // a type that contains itself ends
    auto loop = schema("<xs:schema xmlns:xs='x'><xs:simpleType name='a'><xs:union memberTypes='a'/></xs:simpleType><xs:group name='g'><xs:sequence><xs:group ref='g'/></xs:sequence></xs:group>"
                       "<xs:element name='r'><xs:complexType><xs:group ref='g'/><xs:attribute name='v' type='a'/></xs:complexType></xs:element></xs:schema>");
    validate(loop, "<r v='1'><r/></r>");
}
