#include <Kodat/Schema/FieldInfo.h>
#include <Kodat/Schema/MetadataTree.h>
#include <Kodat/Schema/TypeDescriptor.h>

#include <cassert>
#include <complex>
#include <cstdint>
#include <iostream>
#include <stdexcept>
#include <string>
#include <vector>

using namespace kodat::schema;

static_assert(SerializableValue<double>);
static_assert(SerializableValue<float>);
static_assert(SerializableValue<std::int64_t>);
static_assert(SerializableValue<std::uint32_t>);
static_assert(SerializableValue<bool>);
static_assert(SerializableValue<std::complex<double>>);
static_assert(!SerializableValue<char>);
static_assert(!SerializableValue<long double>);

static_assert(Serializable<double>::descriptor.kind == ScalarKind::FLOAT);
static_assert(Serializable<double>::descriptor.bits == 64);
static_assert(Serializable<double>::descriptor.components == 1);
static_assert(Serializable<std::complex<double>>::descriptor.components == 2);
static_assert(Serializable<std::complex<double>>::descriptor.name == "complex");

template <typename Exc, typename Fn>
void expectThrow(Fn&& fn) {
  bool threw = false;
  try {
    fn();
  } catch (const Exc&) {
    threw = true;
  }
  assert(threw);
}

int main() {
  MetadataTree t;
  t.set("kosmic.core/clock/t", 1.5);
  t.set("kosmic.core/clock/step", std::uint64_t{42});
  t.set("kosmic.cli/author", "amir");
  t.set("user/flag", true);
  t.set("kosmic.core/decomposition/extents", std::vector<std::int64_t>{64, 64, 64});

  assert(t.require<double>("kosmic.core/clock/t") == 1.5);
  assert(t.require<std::uint64_t>("kosmic.core/clock/step") == 42u);
  assert(t.require<std::string>("kosmic.cli/author") == "amir");
  assert(t.require<bool>("user/flag") == true);
  assert((t.require<std::vector<std::int64_t>>("kosmic.core/decomposition/extents") ==
          std::vector<std::int64_t>{64, 64, 64}));

  // Subtree and merge are inverse operations
  MetadataTree sub = t.subtree("kosmic.core/clock");
  assert(sub.size() == 2);
  assert(sub.require<double>("t") == 1.5);
  MetadataTree rebuilt;
  rebuilt.merge(sub, "kosmic.core/clock");
  assert(rebuilt.subtree("kosmic.core/clock") == sub);

  // Key validation
  expectThrow<std::invalid_argument>([&] { t.set("", 1.0); });
  expectThrow<std::invalid_argument>([&] { t.set("a//b", 1.0); });
  expectThrow<std::invalid_argument>([&] { t.set("bad key!", 1.0); });
  expectThrow<std::invalid_argument>([&] { (void)t.require<double>("missing/key"); });

  // FieldInfo sizing
  FieldInfo fi;
  fi.sector = "scalar";
  fi.field = "phi";
  fi.placement = Placement::SITE;
  fi.type = Serializable<double>::descriptor;
  fi.extents = {8, 8, 8};
  assert(fi.valueCount() == 512);
  assert(fi.byteCount() == 512 * sizeof(double));

  std::cout << "test_kodat_schema OK\n";
  return 0;
}
