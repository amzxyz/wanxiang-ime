#include "stdafx.h"
#include "Deserializer.h"
#include "Configurator.h"
#include <StyleWire.h>

using namespace weasel;

Deserializer::Ptr Configurator::Create(ResponseParser* pTarget) {
  return Deserializer::Ptr(new Configurator(pTarget));
}

Configurator::Configurator(ResponseParser* pTarget) : Deserializer(pTarget) {}

Configurator::~Configurator() {}

void Configurator::Store(Deserializer::KeyType const& key,
                         std::wstring const& value) {
  if (key.size() < 2)
    return;
  if (key[1] == kPanelButtonsKey) {
    if (m_pTarget->p_style)
      DecodePanelButtons(value, *m_pTarget->p_style);
    return;
  }
  if (key[1] == kAuxiliaryColorsKey) {
    if (m_pTarget->p_style)
      DecodeAuxiliaryColors(value, *m_pTarget->p_style);
    return;
  }
  auto* config = m_pTarget->p_config;
  if (!config)
    return;
  if (key[1] == L"inline_preedit") {
    config->inline_preedit = !value.empty() && value != L"0";
  }
}
