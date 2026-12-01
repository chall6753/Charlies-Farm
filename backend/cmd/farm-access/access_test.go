package main

import (
	"crypto"
	"crypto/rand"
	"crypto/rsa"
	"crypto/sha256"
	"encoding/base64"
	"encoding/json"
	"strings"
	"testing"
	"time"
)

func TestAccessVerifierRequiresSignedOwnerSession(t *testing.T) {
	key, err := rsa.GenerateKey(rand.Reader, 2048)
	if err != nil {
		t.Fatal(err)
	}
	now := time.Now()
	verifier, err := newAccessVerifier("farm-test", strings.Repeat("a", 64), "owner@example.com")
	if err != nil {
		t.Fatal(err)
	}
	verifier.keys = map[string]*rsa.PublicKey{"test": &key.PublicKey}
	verifier.keysExpire = now.Add(time.Hour)
	verifier.nextFetch = now.Add(time.Hour)
	sign := func(email, audience string, expiry int64) string {
		payload, _ := json.Marshal(map[string]any{
			"iss": verifier.issuer, "aud": []string{audience}, "email": email, "exp": expiry,
		})
		body := base64.RawURLEncoding.EncodeToString([]byte(`{"alg":"RS256","kid":"test"}`)) +
			"." + base64.RawURLEncoding.EncodeToString(payload)
		digest := sha256.Sum256([]byte(body))
		signature, err := rsa.SignPKCS1v15(rand.Reader, key, crypto.SHA256, digest[:])
		if err != nil {
			t.Fatal(err)
		}
		return body + "." + base64.RawURLEncoding.EncodeToString(signature)
	}
	expiry := now.Add(time.Minute).Unix()
	valid := sign(verifier.owner, verifier.audience, expiry)
	if !verifier.valid(valid) {
		t.Fatal("valid owner session rejected")
	}
	for _, token := range []string{
		sign("another@example.com", verifier.audience, expiry),
		sign(verifier.owner, "other-application", expiry),
		sign(verifier.owner, verifier.audience, now.Add(-time.Minute).Unix()),
		valid[:strings.LastIndex(valid, ".")+1] + "AAAA",
	} {
		if verifier.valid(token) {
			t.Fatal("unauthorized session accepted")
		}
	}
}
