#pragma once

#include <Kodat/Schema/FieldInfo.h>
#include <Kodat/Schema/MetadataTree.h>
#include <Kodat/Schema/TypeDescriptor.h>

#include <hdf5.h>

#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <span>
#include <stdexcept>
#include <string>
#include <string_view>
#include <vector>

namespace kodat::hdf5 {

namespace detail {

inline hid_t ensureGroup(hid_t parent, std::string_view path) {
  std::size_t pos = 0;
  hid_t cur = parent;
  bool ownsCur = false;
  while (pos < path.size()) {
    const std::size_t slash = path.find('/', pos);
    const std::string seg(path.substr(pos, slash == std::string_view::npos ? std::string_view::npos : slash - pos));
    if (!seg.empty()) {
      hid_t next = H5Lexists(cur, seg.c_str(), H5P_DEFAULT) > 0
                       ? H5Gopen2(cur, seg.c_str(), H5P_DEFAULT)
                       : H5Gcreate2(cur, seg.c_str(), H5P_DEFAULT, H5P_DEFAULT, H5P_DEFAULT);
      if (next < 0) {
        if (ownsCur) H5Gclose(cur);
        throw std::runtime_error("KodatFile: failed to open/create HDF5 group '" + seg + "'");
      }
      if (ownsCur) H5Gclose(cur);
      cur = next;
      ownsCur = true;
    }
    if (slash == std::string_view::npos) break;
    pos = slash + 1;
  }
  return cur;
}

inline hid_t nativeH5Type(const schema::TypeDescriptor& td) {
  if (td.kind == schema::ScalarKind::FLOAT && td.bits == 64) return H5T_NATIVE_DOUBLE;
  if (td.kind == schema::ScalarKind::FLOAT && td.bits == 32) return H5T_NATIVE_FLOAT;
  if (td.kind == schema::ScalarKind::INT && td.bits == 64) return H5T_NATIVE_INT64;
  if (td.kind == schema::ScalarKind::INT && td.bits == 32) return H5T_NATIVE_INT32;
  if (td.kind == schema::ScalarKind::UINT && td.bits == 64) return H5T_NATIVE_UINT64;
  if (td.kind == schema::ScalarKind::UINT && td.bits == 32) return H5T_NATIVE_UINT32;
  if (td.kind == schema::ScalarKind::BOOL) return H5T_NATIVE_UINT8;
  return H5T_NATIVE_B8;
}

inline void writeStringAttr(hid_t loc, const char* name, std::string_view val) {
  if (H5Aexists(loc, name) > 0) H5Adelete(loc, name);
  const hid_t strType = H5Tcopy(H5T_C_S1);
  H5Tset_size(strType, val.size() > 0 ? val.size() : 1);
  H5Tset_cset(strType, H5T_CSET_UTF8);
  const hid_t space = H5Screate(H5S_SCALAR);
  const hid_t attr = H5Acreate2(loc, name, strType, space, H5P_DEFAULT, H5P_DEFAULT);
  const char empty = '\0';
  H5Awrite(attr, strType, val.empty() ? &empty : val.data());
  H5Aclose(attr);
  H5Sclose(space);
  H5Tclose(strType);
}

inline void writeMetadataTree(hid_t group, const schema::MetadataTree& tree) {
  for (const auto& [k, val] : tree.entries()) {
    if (H5Aexists(group, k.c_str()) > 0) H5Adelete(group, k.c_str());
    std::visit(
        [&](const auto& v) {
          using T = std::decay_t<decltype(v)>;
          if constexpr (std::is_same_v<T, bool>) {
            const std::uint8_t b = v ? 1u : 0u;
            const hid_t sp = H5Screate(H5S_SCALAR);
            const hid_t a = H5Acreate2(group, k.c_str(), H5T_NATIVE_UINT8, sp, H5P_DEFAULT, H5P_DEFAULT);
            H5Awrite(a, H5T_NATIVE_UINT8, &b);
            H5Aclose(a);
            H5Sclose(sp);
          } else if constexpr (std::is_same_v<T, std::int64_t>) {
            const hid_t sp = H5Screate(H5S_SCALAR);
            const hid_t a = H5Acreate2(group, k.c_str(), H5T_NATIVE_INT64, sp, H5P_DEFAULT, H5P_DEFAULT);
            H5Awrite(a, H5T_NATIVE_INT64, &v);
            H5Aclose(a);
            H5Sclose(sp);
          } else if constexpr (std::is_same_v<T, double>) {
            const hid_t sp = H5Screate(H5S_SCALAR);
            const hid_t a = H5Acreate2(group, k.c_str(), H5T_NATIVE_DOUBLE, sp, H5P_DEFAULT, H5P_DEFAULT);
            H5Awrite(a, H5T_NATIVE_DOUBLE, &v);
            H5Aclose(a);
            H5Sclose(sp);
          } else if constexpr (std::is_same_v<T, std::string>) {
            writeStringAttr(group, k.c_str(), v);
          } else if constexpr (std::is_same_v<T, std::vector<std::int64_t>>) {
            const hsize_t dim = v.size();
            const hid_t sp = H5Screate_simple(1, &dim, nullptr);
            const hid_t a = H5Acreate2(group, k.c_str(), H5T_NATIVE_INT64, sp, H5P_DEFAULT, H5P_DEFAULT);
            if (!v.empty()) H5Awrite(a, H5T_NATIVE_INT64, v.data());
            H5Aclose(a);
            H5Sclose(sp);
          } else if constexpr (std::is_same_v<T, std::vector<double>>) {
            const hsize_t dim = v.size();
            const hid_t sp = H5Screate_simple(1, &dim, nullptr);
            const hid_t a = H5Acreate2(group, k.c_str(), H5T_NATIVE_DOUBLE, sp, H5P_DEFAULT, H5P_DEFAULT);
            if (!v.empty()) H5Awrite(a, H5T_NATIVE_DOUBLE, v.data());
            H5Aclose(a);
            H5Sclose(sp);
          }
        },
        val);
  }
}

}  // namespace detail

/// C++20 HDF5 container writer/reader implementing KODAT-SPEC-001.
class KodatFile {
public:
  static KodatFile create(const std::filesystem::path& path) {
    const hid_t fid = H5Fcreate(path.c_str(), H5F_ACC_TRUNC, H5P_DEFAULT, H5P_DEFAULT);
    if (fid < 0) throw std::runtime_error("KodatFile: failed to create " + path.string());
    detail::writeStringAttr(fid, "kodat/schema_version", schema::kSchemaVersion);
    detail::writeStringAttr(fid, "kodat/format", "kodat-hdf5");
    return KodatFile(fid);
  }

  static KodatFile openReadWrite(const std::filesystem::path& path) {
    const hid_t fid = H5Fopen(path.c_str(), H5F_ACC_RDWR, H5P_DEFAULT);
    if (fid < 0) throw std::runtime_error("KodatFile: failed to open " + path.string());
    return KodatFile(fid);
  }

  ~KodatFile() {
    if (fid_ >= 0) H5Fclose(fid_);
  }
  KodatFile(const KodatFile&) = delete;
  KodatFile& operator=(const KodatFile&) = delete;
  KodatFile(KodatFile&& other) noexcept : fid_(other.fid_) { other.fid_ = -1; }

  void writeFieldDataset(std::string_view groupPath, const schema::FieldInfo& info,
                         std::span<const std::byte> data, int compressionLevel = 4) {
    if (data.size() != info.byteCount()) {
      throw std::invalid_argument("KodatFile: byte span length mismatch for field " + info.field);
    }
    const hid_t grp = detail::ensureGroup(fid_, std::string(groupPath) + "/" + info.sector);
    std::vector<hsize_t> dims;
    if (info.placement == schema::Placement::HOMOGENEOUS) {
      dims.push_back(1);
    } else {
      for (auto it = info.extents.rbegin(); it != info.extents.rend(); ++it) dims.push_back(*it);
      if (info.valuesPerSite > 1) dims.push_back(info.valuesPerSite);
    }
    if (info.type.components > 1) dims.push_back(info.type.components);

    const hid_t space = H5Screate_simple(static_cast<int>(dims.size()), dims.data(), nullptr);
    const hid_t dcpl = H5Pcreate(H5P_DATASET_CREATE);
    H5Pset_chunk(dcpl, static_cast<int>(dims.size()), dims.data());
    H5Pset_fletcher32(dcpl);
    if (compressionLevel > 0) H5Pset_deflate(dcpl, static_cast<unsigned>(compressionLevel));

    const hid_t h5t = detail::nativeH5Type(info.type);
    const hid_t dset = H5Dcreate2(grp, info.field.c_str(), h5t, space, H5P_DEFAULT, dcpl, H5P_DEFAULT);
    if (dset < 0) {
      H5Pclose(dcpl);
      H5Sclose(space);
      H5Gclose(grp);
      throw std::runtime_error("KodatFile: failed to create dataset " + info.field);
    }
    H5Dwrite(dset, h5t, H5S_ALL, H5S_ALL, H5P_DEFAULT, data.data());
    detail::writeStringAttr(dset, "kodat/type_name", info.type.name);
    H5Dclose(dset);
    H5Pclose(dcpl);
    H5Sclose(space);
    H5Gclose(grp);
  }

  /// Atomically publishes a staged checkpoint into committed/.
  void commitCheckpoint(std::string_view stagePath, std::string_view ckptId) {
    const std::string src = std::string(stagePath) + "/checkpoints/.staging/" + std::string(ckptId);
    const std::string dstParent = std::string(stagePath) + "/checkpoints/committed";
    const hid_t parent = detail::ensureGroup(fid_, dstParent);
    H5Gclose(parent);
    const std::string dst = dstParent + "/" + std::string(ckptId);
    const hid_t g = H5Gopen2(fid_, src.c_str(), H5P_DEFAULT);
    const std::uint8_t one = 1u;
    const hid_t sp = H5Screate(H5S_SCALAR);
    const hid_t a = H5Acreate2(g, "kodat/committed", H5T_NATIVE_UINT8, sp, H5P_DEFAULT, H5P_DEFAULT);
    H5Awrite(a, H5T_NATIVE_UINT8, &one);
    H5Aclose(a);
    H5Sclose(sp);
    H5Gclose(g);
    H5Fflush(fid_, H5F_SCOPE_GLOBAL);
    if (H5Lmove(fid_, src.c_str(), fid_, dst.c_str(), H5P_DEFAULT, H5P_DEFAULT) < 0) {
      throw std::runtime_error("KodatFile: failed to commit checkpoint " + std::string(ckptId));
    }
    H5Fflush(fid_, H5F_SCOPE_GLOBAL);
  }

  void writeMetadata(std::string_view groupPath, const schema::MetadataTree& tree) {
    const hid_t grp = detail::ensureGroup(fid_, groupPath);
    detail::writeMetadataTree(grp, tree);
    H5Gclose(grp);
  }

  void flush() { H5Fflush(fid_, H5F_SCOPE_GLOBAL); }
  hid_t handle() const noexcept { return fid_; }

private:
  explicit KodatFile(hid_t fid) : fid_(fid) {}
  hid_t fid_ = -1;
};

}  // namespace kodat::hdf5
