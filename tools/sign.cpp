// MIT License - Copyright (c) fintonlabs.com
// Makes the update key and signs the update list. The private half is only ever read from standard input.
//   sign keygen              prints a new private seed (64 hex letters)
//   sign public  < seed      prints src/PublicKey.h
//   sign file <f> < seed     prints the signature of f
#include "../third_party/monocypher/monocypher.h"
#include <cstdio>
#include <cstring>
#include <fstream>
#include <iostream>
#include <iterator>
#include <string>
#include <vector>
static void hex(const uint8_t* p, int n) { for (int i = 0; i < n; ++i) std::printf("%02x", p[i]); std::printf("\n"); }
int main(int argc, char** argv) {
    const std::string mode = argc > 1 ? argv[1] : "";
    uint8_t seed[32], secret[64], pub[32], sig[64];
    if (mode == "keygen") { std::ifstream r("/dev/urandom", std::ios::binary); if (!r.read((char*) seed, 32)) return 1; hex(seed, 32); return 0; }
    std::string s; std::cin >> s; if (s.size() != 64) { std::fprintf(stderr, "no private key given\n"); return 1; }
    for (int i = 0; i < 32; ++i) seed[i] = (uint8_t) std::stoi(s.substr((size_t) i * 2, 2), nullptr, 16);
    crypto_eddsa_key_pair(secret, pub, seed);
    if (mode == "public") {
        std::printf("// The public half of the key that signs updates. Written by tools/sign.cpp.\n#pragma once\n#include <cstdint>\nnamespace fl { inline constexpr uint8_t kUpdateKey[32] = {");
        for (int i = 0; i < 32; ++i) std::printf("%s0x%02x", i ? ", " : "", pub[i]);
        std::printf("}; }\n"); return 0;
    }
    if (mode == "file" && argc > 2) {
        std::ifstream f(argv[2], std::ios::binary); const std::vector<char> b((std::istreambuf_iterator<char>(f)), {});
        if (b.empty()) return 1;
        crypto_eddsa_sign(sig, secret, (const uint8_t*) b.data(), b.size()); hex(sig, 64); return 0;
    }
    return 1;
}
