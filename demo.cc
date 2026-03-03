
#include <algorithm>
#include <bit>
#include <cstdint>
#include <iostream>
#include <optional>
#include <variant>

#pragma pack(push, 1)

template<uint32_t FOURCC>
struct BoxMap {};

constexpr uint32_t MakeFourCC(const char* s) {
  return (static_cast<uint32_t>(s[3]+0x20) << 24) |
         (static_cast<uint32_t>(s[2]+0x20) << 16) |
         (static_cast<uint32_t>(s[1]+0x20) << 8)  |
         (static_cast<uint32_t>(s[0]+0x20));
}

template <typename T>
class big_endian {
 public:
  static_assert(std::is_integral_v<T>, "big_endian requires integral type");
  T value;
  constexpr operator T() const {
    return from_big_endian(value);
  }

private:
  static constexpr T from_big_endian(T big_endian_val) {
    if constexpr (std::endian::native == std::endian::big) {
      return big_endian_val;
    } else {
      return std::byteswap(big_endian_val);
    }
  }
};

template<typename Box>
struct BoxHeader {
 public:
  using BoxImpl = Box;
 private:
  big_endian<uint32_t> size;
  uint32_t type;
  union {
    Box impl;
    struct {
      big_endian<uint64_t> large_size;
      Box large_impl;
    };
  };

 public:
  std::optional<uint64_t> Size() const {
    if (size == 0) return std::nullopt;
    if (size == 1) return large_size;
    return size;
  }

  const Box& Impl() const {
    if (size == 1) return large_impl;
    return impl;
  }

  const uint32_t Type() const {
    return type;
  }
};

template<typename Box>
struct FullBoxHeader {
 public:
  using BoxImpl = Box;
 private:
  big_endian<uint32_t> size;
  uint32_t type;
  union {
    struct {
      uint8_t version;
      uint32_t flags;
      Box impl;
    };
    struct {
      big_endian<uint64_t> large_size;
      uint8_t large_version;
      uint32_t large_flags;
      Box large_impl;
    };
  };

 public:
  std::optional<uint64_t> Size() const {
    if (size == 0) return std::nullopt;
    if (size == 1) return large_size;
    return size;
  }

  const Box& Impl() const {
    if (size == 1) return large_impl;
    return impl;
  }

  uint8_t Version() const {
    return (size == 1) ? large_version : version;
  }

  uint32_t Flags() const {
    return (size == 1) ? large_flags : flags;
  }

  const uint32_t Type() const {
    return type;
  }
};

template<typename Parent, typename... Potential>
struct BoxSequence {
 private:
  using Stub = BoxHeader<uint8_t>;
  struct BoxIterator {
   private:
    using Result = std::variant<nullptr_t, const typename Potential::Header*...>;
    std::span<const uint8_t> mem;

    static constexpr Result Dispatch(uint32_t type, const uint8_t* data) {
      Result result = nullptr;
      ((Potential::Code == type ? (result = &Potential::At({const_cast<uint8_t*>(data), 0}), true) : false) || ...);
      return result;
    }
   
   public:
    BoxIterator(decltype(BoxIterator::mem) memory) : mem(memory) {}

    constexpr Result operator*() const {
        std::cout << "MEM SIZE = " << mem.size() << "\n";
        std::cout << "STUB SIZE = " << sizeof(Stub) << "\n";
      if (mem.size() < sizeof(Stub)-8) return nullptr;
      const Stub* try_header = reinterpret_cast<const Stub*>(mem.data());
      std::cout << "try_header.size = " << try_header->Size().value() << "\n";
      if (try_header->Size() > mem.size()) return nullptr;
      return Dispatch(try_header->Type(), mem.data());
    }

    constexpr Result* operator->() const {
      // Implement later.
      return nullptr;
    }

    BoxIterator operator++(int) {
      BoxIterator temp = *this;
      ++(*this);
      return temp;
    }

    BoxIterator& operator++() {
      std::span<const uint8_t> done;
      if (mem.size() < sizeof(Stub)-8) {
        mem = done;
        return *this;
      }
      const Stub* try_header = reinterpret_cast<const Stub*>(mem.data());
      if (!try_header->Size().has_value()) {
        mem = done;
        return *this;
      }
      if (*try_header->Size() > mem.size()) return *this;
      mem = mem.subspan(static_cast<size_t>(*try_header->Size()));
      return *this;
    }

    constexpr bool operator==(const BoxIterator& other) const {
      if (mem.size() == 0 && other.mem.size() == 0) return true;
      return mem.data() == other.mem.data() && mem.size() == other.mem.size();
    }

    constexpr bool operator!=(const BoxIterator& other) const {
      return !(*this == other);
    }
  };

 public:
  BoxIterator begin() const {
    // This iterator is always the final thing in a box definition. So if we
    // know this address, we can rewind the pointer by `box_size` and rip the
    // owner's box size from a stub header.
    const uint8_t* last_member_addr = reinterpret_cast<const uint8_t*>(this);
    // Subtracting by this amount puts us back at the first member _before_ the
    // struct. This is either a 64 bit number for large size, or a fourcc and a
    // 32 bit size.
    int32_t struct_data_size = sizeof(typename Parent::Header) - 9;
    const uint8_t* lower_half = &last_member_addr[4-struct_data_size];
    const uint8_t* upper_half = &last_member_addr[-struct_data_size];
    const uint32_t* as_fourcc = reinterpret_cast<const uint32_t*>(lower_half);
    const big_endian<uint32_t>* as_size = reinterpret_cast<const big_endian<uint32_t>*>(upper_half);
    if (*as_fourcc == Parent::Code) {
      std::span<const uint8_t> itermem = {
        last_member_addr, *as_size - struct_data_size};
      return itermem;
    } else {
      const big_endian<uint64_t>* as_size = reinterpret_cast<const big_endian<uint64_t>*>(upper_half);
      std::span<const uint8_t> itermem = {
        last_member_addr, *as_size - struct_data_size};
      return itermem;
    }
  }

  BoxIterator end() const {
    std::span<const uint8_t> itermem;
    return itermem;
  }
};

#define DECLBOX(NAME, HEADER, ...) \
  struct NAME { \
   private: \
    struct __impl __VA_ARGS__ __attribute__((packed)); \
    HEADER<__impl> box; \
   public: \
    using Header = HEADER<__impl>; \
    static constexpr uint32_t Code = MakeFourCC(#NAME); \
    static const Header& At(std::span<uint8_t> addr) { \
      return reinterpret_cast<NAME*>(addr.data())->box; \
    } \
  }

#define BOX_ALIAS(NAME, ...) \
  ;


DECLBOX(MDAT, BoxHeader, {
  uint8_t data[];
});

DECLBOX(FTYP, BoxHeader, {
  uint32_t major_brand;
  uint32_t minor_version;
  uint32_t compatible_brands[];
});

DECLBOX(TKHD, FullBoxHeader, {
  union {
    struct {
      uint32_t creation_time;
      uint32_t modification_time;
      uint32_t track_id;
      uint32_t reserved_1;
      uint32_t duration;
      uint32_t reserved_2;
      int16_t  layer;
      int16_t  alternate_group;
      int16_t  volume;
      uint16_t reserved_3;
      int32_t  matrix[9];
      uint32_t width;
      uint32_t height;
    };
    struct {
      uint64_t l_creation_time;
      uint64_t l_modification_time;
      uint32_t l_track_id;
      uint32_t l_reserved_1;
      uint64_t l_duration;
      uint32_t l_reserved_2;
      int16_t  l_layer;
      int16_t  l_alternate_group;
      int16_t  l_volume;
      uint16_t l_reserved_3;
      int32_t  l_matrix[9];
      uint32_t l_width;
      uint32_t l_height;
    };
  };
});

DECLBOX(HINT, BoxHeader, {
  big_endian<uint32_t> track_ids[];
});
BOX_ALIAS(HINT, CDSC, FONT, HIND, VDEP, VPLX, SUBT);

DECLBOX(TREF, BoxHeader, {
  BoxSequence<TREF, HINT> reftypes;
});

DECLBOX(TRAK, BoxHeader, {
  BoxSequence<TRAK, TREF, TKHD> boxes;
});





void _mdat() {
  uint8_t stream[] = {
    0x00, 0x00, 0x00, 0x0c, // size = 12
    0x6d, 0x64, 0x61, 0x74, // type = 'mdat'
    0x01, 0x02, 0x03, 0x04, // data
  };

  const auto& mdat = MDAT::At(stream);
  std::cout << mdat.Size().value_or(999) << "\n";
  std::cout << "0: " << static_cast<int>(mdat.Impl().data[0]) << "\n";
  std::cout << "1: " <<  static_cast<int>(mdat.Impl().data[1]) << "\n";
  std::cout << "2: " <<  static_cast<int>(mdat.Impl().data[2]) << "\n";
}

void _tref() {
  uint8_t stream[] = {
    0x00, 0x00, 0x00, 0x14, // size = 20
    0x74, 0x72, 0x65, 0x66, // type = 'tref'
    0x00, 0x00, 0x00, 0x0c, // sub-size = 12
    0x68, 0x69, 0x6e, 0x74, // sub-type = 'hint'
    0x00, 0x00, 0x00, 0x01, // track_id = 1
  };

  const auto& tref = TREF::At(stream);
  std::cout << tref.Size().value_or(999) << "\n";

  int count = 0;
  for (const auto& iter : tref.Impl().reftypes) {
    std::cout << "Child idx = " << iter.index() << "\n";
    switch(iter.index()) {
      case 1:
        const auto* child = std::get<const HINT::Header*>(iter);
        std::cout << std::hex << child->Impl().track_ids[0] << "\n";
        break;
    }
  }

}

int main() {
  _tref();
}