package main

import (
	"crypto"
	"crypto/rsa"
	"crypto/sha256"
	"crypto/x509"
	"encoding/base64"
	"encoding/json"
	"encoding/pem"
	"errors"
	"io"
	"net/http"
	"regexp"
	"slices"
	"strings"
	"sync"
	"time"
)

var accessTeamName = regexp.MustCompile(`^[a-z0-9](?:[a-z0-9-]{0,61}[a-z0-9])?$`)
var accessAudience = regexp.MustCompile(`^[a-f0-9]{64}$`)

type accessVerifier struct {
	issuer, audience, owner string
	client                  *http.Client
	mu                      sync.Mutex
	keys                    map[string]*rsa.PublicKey
	nextFetch, keysExpire   time.Time
}

func newAccessVerifier(team, audience, owner string) (*accessVerifier, error) {
	if !accessTeamName.MatchString(team) || !accessAudience.MatchString(audience) {
		return nil, errors.New("set the Cloudflare Access team and the application audience tag")
	}
	return &accessVerifier{
		issuer:   "https://" + team + ".cloudflareaccess.com",
		audience: audience, owner: owner,
		client: &http.Client{
			Timeout:       2 * time.Second,
			CheckRedirect: func(*http.Request, []*http.Request) error { return http.ErrUseLastResponse },
		},
	}, nil
}

func (v *accessVerifier) valid(token string) bool {
	if len(token) > 8192 {
		return false
	}
	parts := strings.Split(token, ".")
	if len(parts) != 3 {
		return false
	}
	var header struct {
		Algorithm string `json:"alg"`
		KeyID     string `json:"kid"`
	}
	var claims struct {
		Issuer   string   `json:"iss"`
		Audience []string `json:"aud"`
		Email    string   `json:"email"`
		Expires  int64    `json:"exp"`
		NotYet   int64    `json:"nbf"`
	}
	decode := func(part string, target any) bool {
		data, err := base64.RawURLEncoding.DecodeString(part)
		return err == nil && json.Unmarshal(data, target) == nil
	}
	now := time.Now()
	if !decode(parts[0], &header) || header.Algorithm != "RS256" || header.KeyID == "" ||
		!decode(parts[1], &claims) || claims.Issuer != v.issuer || !slices.Contains(claims.Audience, v.audience) ||
		!strings.EqualFold(claims.Email, v.owner) || claims.Expires <= now.Unix() || claims.NotYet > now.Unix() {
		return false
	}
	signature, err := base64.RawURLEncoding.DecodeString(parts[2])
	if err != nil {
		return false
	}
	key := v.signingKey(header.KeyID, now)
	if key == nil {
		return false
	}
	digest := sha256.Sum256([]byte(parts[0] + "." + parts[1]))
	return rsa.VerifyPKCS1v15(key, crypto.SHA256, digest[:], signature) == nil
}

func (v *accessVerifier) signingKey(kid string, now time.Time) *rsa.PublicKey {
	v.mu.Lock()
	defer v.mu.Unlock()
	if key := v.keys[kid]; key != nil && now.Before(v.keysExpire) {
		return key
	}
	if now.Before(v.nextFetch) {
		return nil
	}
	v.nextFetch = now.Add(time.Minute)
	resp, err := v.client.Get(v.issuer + "/cdn-cgi/access/certs")
	if err != nil {
		return nil
	}
	defer resp.Body.Close()
	var response struct {
		Certificates []struct {
			ID          string `json:"kid"`
			Certificate string `json:"cert"`
		} `json:"public_certs"`
	}
	if resp.StatusCode != http.StatusOK || json.NewDecoder(io.LimitReader(resp.Body, 64*1024)).Decode(&response) != nil {
		return nil
	}
	keys := make(map[string]*rsa.PublicKey)
	for _, entry := range response.Certificates {
		block, _ := pem.Decode([]byte(entry.Certificate))
		if block == nil {
			continue
		}
		cert, err := x509.ParseCertificate(block.Bytes)
		if err != nil {
			continue
		}
		if key, ok := cert.PublicKey.(*rsa.PublicKey); ok && key.N.BitLen() >= 2048 {
			keys[entry.ID] = key
		}
	}
	v.keys, v.keysExpire = keys, now.Add(5*time.Minute)
	return keys[kid]
}
