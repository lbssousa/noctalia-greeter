#include "auth/fido_device.h"
#include "auth/pin_prompt.h"

#include <cstdint>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <string>
#include <unistd.h>
#include <vector>

namespace {
  void check(bool ok) {
    if (!ok) {
      std::abort();
    }
  }

  namespace fs = std::filesystem;
  using Bytes = std::vector<std::uint8_t>;

  // The start of a YubiKey's two HID interfaces.
  const Bytes kFido{0x06, 0xD0, 0xF1, 0x09, 0x01, 0xA1, 0x01, 0x09, 0x20, 0x15, 0x00, 0xC0};
  const Bytes kKeyboard{0x05, 0x01, 0x09, 0x06, 0xA1, 0x01, 0x05, 0x07, 0x19, 0xE0, 0xC0};

  void descriptors() {
    check(fido_device::isFidoReportDescriptor(kFido));
    check(!fido_device::isFidoReportDescriptor(kKeyboard));
    check(!fido_device::isFidoReportDescriptor({}));
    // The same bytes as the data of another item (a 4-byte logical maximum) are not a usage page.
    check(!fido_device::isFidoReportDescriptor(Bytes{0x27, 0x06, 0xD0, 0xF1, 0x00, 0xC0}));
    // After a long item, and in the 4-byte form.
    check(fido_device::isFidoReportDescriptor(Bytes{0xFE, 0x02, 0x10, 0x00, 0x00, 0x06, 0xD0, 0xF1}));
    check(fido_device::isFidoReportDescriptor(Bytes{0x07, 0xD0, 0xF1, 0x00, 0x00}));
    // Cut short.
    check(!fido_device::isFidoReportDescriptor(Bytes{0x06, 0xD0}));
    check(!fido_device::isFidoReportDescriptor(Bytes{0x06}));
    check(!fido_device::isFidoReportDescriptor(Bytes{0xFE}));
  }

  void addDevice(const fs::path& root, const std::string& name, const Bytes& descriptor) {
    fs::create_directories(root / name / "device");
    std::ofstream out(root / name / "device" / "report_descriptor", std::ios::binary);
    out.write(reinterpret_cast<const char*>(descriptor.data()), static_cast<std::streamsize>(descriptor.size()));
  }

  void devices() {
    const fs::path root = fs::temp_directory_path() / ("noctalia-hidraw-test-" + std::to_string(::getpid()));
    check(!fido_device::connected(root));     // no such directory
    fs::create_directories(root / "hidraw0"); // no descriptor
    check(!fido_device::connected(root));
    addDevice(root, "hidraw1", kKeyboard);
    check(!fido_device::connected(root));
    addDevice(root, "hidraw2", kFido);
    check(fido_device::connected(root));
    fs::remove_all(root);
  }

  void prompts() {
    using pam_helper::isPinPrompt;
    check(isPinPrompt("Please enter the PIN: "));
    check(isPinPrompt("Security token PIN: "));
    check(isPinPrompt("Sorry, retry security token PIN: "));
    check(!isPinPrompt("Password: "));
    check(!isPinPrompt("Try again with password: "));
    check(!isPinPrompt("Recovery key: "));
    check(!isPinPrompt("SPINNING PINE: "));
  }

} // namespace

int main() {
  descriptors();
  devices();
  prompts();
  return 0;
}
