#include "can/frame.hpp"
#include "test_support.hpp"

int main() {
  using namespace embedded;
  using namespace embedded::can;

  const auto standard = Id::standard(0x123u);
  CHECK(standard.valid());
  CHECK(!standard.is_extended());
  CHECK(standard.raw() == 0x123u);

  const auto extended = Id::extended(0x18FE'B7F9u);
  CHECK(extended.valid());
  CHECK(extended.is_extended());
  CHECK(extended.raw() == 0x18FE'B7F9u);

  CHECK(!Id::standard(0x800u).valid());
  CHECK(!Id::extended(0x2000'0000u).valid());
  CHECK(Id::standard(0x123u) == Id::standard(0x123u));
  CHECK(!(Id::standard(0x123u) == Id::extended(0x123u)));

  CHECK(payload_size(Dlc::d0) == 0u);
  CHECK(payload_size(Dlc::d8) == 8u);
  CHECK(payload_size(Dlc::d12) == 12u);
  CHECK(payload_size(Dlc::d64) == 64u);
  CHECK(!is_fd_size(Dlc::d8));
  CHECK(is_fd_size(Dlc::d12));

  Frame classic{};
  classic.id = Id::standard(0x321u);
  classic.dlc = Dlc::d8;
  CHECK(classic.valid());
  CHECK(classic.size() == 8u);
  classic.data[0] = std::byte{0xA5};
  CHECK(classic.bytes()[0] == std::byte{0xA5});

  Frame remote{};
  remote.id = Id::standard(0x321u);
  remote.dlc = Dlc::d0;
  remote.rtr = true;
  CHECK(remote.valid());

  Frame fd{};
  fd.id = Id::extended(0x18FE'B7F9u);
  fd.dlc = Dlc::d64;
  fd.fd = true;
  fd.brs = true;
  CHECK(fd.valid());
  CHECK(fd.size() == 64u);

  Frame bad_fd{};
  bad_fd.id = Id::standard(1u);
  bad_fd.dlc = Dlc::d12;
  bad_fd.fd = false;
  CHECK(!bad_fd.valid());

  Frame bad_remote{};
  bad_remote.id = Id::standard(1u);
  bad_remote.fd = true;
  bad_remote.rtr = true;
  CHECK(!bad_remote.valid());

  CHECK(classic == classic);
  auto copy = classic;
  copy.data[0] = std::byte{0x5A};
  CHECK(!(classic == copy));

  return embedded::test::finish("test_can_frame");
}