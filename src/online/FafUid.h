// scfa-re: Supreme Commander: Forged Alliance engine reconstruction.
// Copyright (c) 2026 Draiget and contributors. Source-available; see LICENSE.
#pragma once

/**
 * Added in our engine implementation (issue #542): the lobby's unique_id, made in the game. FAF's lobby wants, at
 * every sign-in, what FAF's faf-uid program (release v4.0.7) prints for the session number: this computer's
 * details as JSON, encrypted to FAF's policy server. This writes the same text the same way, so the game needs no
 * separate program:
 *
 * - The JSON: "2" and then the details as jsoncpp 1.9's styled writer lays them out (tabs, " : ", the keys in byte
 *   order, a nested object on its own line, \uXXXX for anything past ASCII, no newline at the end).
 * - A random AES-128 key and IV; the JSON in AES-CBC with PKCS#7 padding; the AES key in RSA PKCS#1 v1.5 to FAF's
 *   2048-bit modulus (exponent 65537; cmake/ScfaFafUidKey.cmake builds it in, from the repository secret or FAF's
 *   released program).
 * - The answer: base64 of one byte (the padding's length), the IV in base64 (24 characters), the encrypted JSON in
 *   base64 and the encrypted key in base64 (344 characters).
 *
 * The details are read as faf-uid reads them on each system (FafUidMachine*.cpp); one it can't read is "invalid",
 * as faf-uid writes it. FAF has released no faf-uid for Android: there they are what an app is told of its phone.
 */

#include <array>
#include <cstdint>
#include <expected>
#include <string>
#include <string_view>

namespace scfa::online
{
  /** The computer's details faf-uid sends, by the JSON's names. */
  struct FafUidMachine
  {
    std::string uuid;
    std::string model;
    std::string manufacturer;
    std::string displayWidth;
    std::string displayHeight;
    std::string memorySerial0;
    std::string motherboardVendor;
    std::string motherboardName;
    std::string disksControllerId;
    std::string disksVolumeSerial;
    std::string biosManufacturer;
    std::string biosSmbiosVersion;
    std::string biosSerial;
    std::string biosDescription;
    std::string biosDate;
    std::string biosVersion;
    std::string processorName;
    std::string processorId;
    std::string osType;
    std::string osVersion;
  };

  /** This computer's details as faf-uid reads them here (seconds on Windows: WMI). Never fails. */
  [[nodiscard]] FafUidMachine FafUid_ReadMachine();

  /** The text faf-uid encrypts: "2" and the JSON of `session` and `machine`. */
  [[nodiscard]] std::string FafUid_Json(const std::string& session, const FafUidMachine& machine);

  /** `text` encrypted to the RSA-2048 `modulus` (big-endian) the way faf-uid does it, as the lobby takes it. */
  [[nodiscard]] std::expected<std::string, std::string>
  FafUid_Encrypt(const std::string& text, const std::array<std::uint8_t, 256>& modulus);

  /**
   * The modulus of `pem`, a "-----BEGIN PUBLIC KEY-----" RSA-2048 key with exponent 65537, as FAF keeps its key; why
   * not otherwise.
   */
  [[nodiscard]] std::expected<std::array<std::uint8_t, 256>, std::string> FafUid_ModulusFromPem(std::string_view pem);

  /**
   * True when this build holds FAF's key (cmake/ScfaFafUidKey.cmake: the repository secret's PEM, else FAF's
   * released program).
   */
  [[nodiscard]] bool FafUid_KeyBuiltIn();

  /**
   * The unique_id for `session`, made from this computer's details and FAF's key; why not, without the key or on a
   * phone that gives the app no id.
   */
  [[nodiscard]] std::expected<std::string, std::string> FafUid_Make(const std::string& session);
} // namespace scfa::online
