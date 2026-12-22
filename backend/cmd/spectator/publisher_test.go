package main

import (
	"bytes"
	"charlies-farm/simulator/internal/grows"
	"image"
	"image/jpeg"
	"os"
	"path/filepath"
	"testing"
	"time"
)

func TestActiveFrameWindow(t *testing.T) {
	first, today := activeWindow([][]*grows.PublicPlant{{nil, {Planted: "2026-02-20", AgeDays: 10}}, {{Planted: "2026-01-01", AgeDays: 60}}})
	if first != "2026-01-01" || today != "2026-03-02" {
		t.Fatal(first, today)
	}
	var dates []string
	for i := range 64 {
		dates = append(dates, time.Date(2025, 12, 31+i, 0, 0, 0, 0, time.UTC).Format(time.DateOnly))
	}
	frames := frameDates(dates, first, today)
	if len(frames) != 48 || frames[0] != first || frames[47] != today || len(frameDates(dates, "", "")) != 0 || len(frameDates(dates, today, today)) != 0 {
		t.Fatal(frames)
	}
}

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
	dates, err := archiveDates(dir)
	date, earlier := comparisonDates(dates)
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
	dates, err = archiveDates(dir)
	_, earlier = comparisonDates(dates)
	if err != nil || earlier != "2026-11-22" {
		t.Fatalf("weekly comparison selected %q: %v", earlier, err)
	}
	sheet, err := frameSheet(dir, dates)
	if err != nil || bytes.Contains(sheet, private) {
		t.Fatalf("time-lapse metadata or encoding error: %v", err)
	}
	size, err := jpeg.DecodeConfig(bytes.NewReader(sheet))
	if err != nil || size.Width != 2560 || size.Height != 720 {
		t.Fatalf("unexpected sheet size: %v", size)
	}
}
