package main

import (
	"bytes"
	"image"
	"image/jpeg"
	"os"
	"path/filepath"
	"testing"
)

func TestPublicPhotoComparisonAndMetadata(t *testing.T) {
	dir := t.TempDir()
	var source bytes.Buffer
	if err := jpeg.Encode(&source, image.NewRGBA(image.Rect(0, 0, 3, 4)), nil); err != nil {
		t.Fatal(err)
	}
	private := []byte("camera metadata")
	jpegWithMetadata := append([]byte{0xff, 0xd8, 0xff, 0xe1, 0, byte(len(private) + 2)}, private...)
	jpegWithMetadata = append(jpegWithMetadata, source.Bytes()[2:]...)
	for _, name := range []string{"2026-11-27.jpg", "2026-11-29.jpg", "unlisted.jpg"} {
		if err := os.WriteFile(filepath.Join(dir, name), jpegWithMetadata, 0600); err != nil {
			t.Fatal(err)
		}
	}
	date, earlier, err := publicPhotoDates(dir)
	if err != nil || date != "2026-11-29" || earlier != "2026-11-27" {
		t.Fatalf("short archive selected %q and %q: %v", date, earlier, err)
	}
	data, err := encodePublicPhoto(dir, date)
	if err != nil || date != "2026-11-29" || len(data) == 0 || bytes.Contains(data, private) {
		t.Fatalf("unexpected public photo for %q: %v", date, err)
	}
	if _, err := jpeg.Decode(bytes.NewReader(data)); err != nil {
		t.Fatal(err)
	}
	for _, name := range []string{"2026-11-20.jpg", "2026-11-22.jpg", "2026-11-23.jpg"} {
		if err := os.WriteFile(filepath.Join(dir, name), jpegWithMetadata, 0600); err != nil {
			t.Fatal(err)
		}
	}
	_, earlier, err = publicPhotoDates(dir)
	if err != nil || earlier != "2026-11-22" {
		t.Fatalf("weekly comparison selected %q: %v", earlier, err)
	}
}
