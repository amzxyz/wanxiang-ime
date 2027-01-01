#pragma once
#include <ResponseParser.h>
#include <functional>

namespace weasel {

// This runs inside every host application, so a bad or newer payload must not
// interrupt the user. Keep the previous value and only leave a debug trace.
template <typename T>
bool TryDeserialize(const std::wstring& data, T& t) {
  try {
    std::wstringstream ss(data);
    boost::archive::text_wiarchive ia(ss);
    T value = t;  // keep fields that are not part of the archive
    ia >> value;
    t = std::move(value);
    return true;
  } catch (const std::exception& e) {
    const std::string msg =
        std::string("Wanxiang IPC: cannot read response: ") + e.what() + "\n";
    OutputDebugStringA(msg.c_str());
    return false;
  }
}
class Deserializer {
 public:
  typedef std::vector<std::wstring> KeyType;
  typedef std::shared_ptr<Deserializer> Ptr;
  typedef std::function<Ptr(ResponseParser* pTarget)> Factory;

  Deserializer(ResponseParser* pTarget) : m_pTarget(pTarget) {}
  virtual ~Deserializer() {}
  virtual void Store(KeyType const& key, std::wstring const& value) {}

  static void Initialize(ResponseParser* pTarget);
  static void Define(std::wstring const& action, Factory factory);
  static bool Require(std::wstring const& action, ResponseParser* pTarget);

 protected:
  ResponseParser* m_pTarget;

 private:
  static std::map<std::wstring, Factory> s_factories;
};

}  // namespace weasel
