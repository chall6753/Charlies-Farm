// Build a bounded, metadata-free JPEG grid for on-demand public playback.
package main

import (
	"bytes"
	"charlies-farm/simulator/internal/grows"
	"fmt"
	"image"
	"image/jpeg"
	"time"
)

func activeWindow(tent [][]*grows.PublicPlant) (first, today string) {
	for _, row := range tent {
		for _, p := range row {
			if p != nil && (first == "" || p.Planted < first) {
				first = p.Planted
				start, _ := time.Parse(time.DateOnly, first)
				today = start.AddDate(0, 0, p.AgeDays).Format(time.DateOnly)
			}
		}
	}
	return
}

// Preserve both ends of longer runs. Missing days are never interpolated.
func frameDates(dates []string, first, today string) []string {
	var eligible []string
	for _, d := range dates {
		if first != "" && d >= first && d <= today {
			eligible = append(eligible, d)
		}
	}
	if len(eligible) < 2 {
		return nil
	}
	const limit = 48
	if len(eligible) <= limit {
		return eligible
	}
	out := make([]string, limit)
	for i := range out {
		out[i] = eligible[i*(len(eligible)-1)/(limit-1)]
	}
	return out
}

// Decode one original at a time. Fit the entire view inside each 16:9 tile.
func frameSheet(dir string, dates []string) ([]byte, error) {
	const w, h = 640, 360
	sheet := image.NewRGBA(image.Rect(0, 0, 4*w, ((len(dates)+3)/4)*h))
	for i, date := range dates {
		src, err := decodePhoto(dir, date)
		if err != nil {
			return nil, err
		}
		sw, sh := src.Bounds().Dx(), src.Bounds().Dy()
		width, height := max(1, min(w, sw*h/sh)), max(1, min(h, sh*w/sw))
		left, top := i%4*w+(w-width)/2, i/4*h+(h-height)/2
		for y := range height {
			for x := range width {
				sheet.Set(left+x, top+y, src.At(x*sw/width, y*sh/height))
			}
		}
	}
	var buf bytes.Buffer
	for _, quality := range []int{82, 65, 45, 25} {
		buf.Reset()
		if err := jpeg.Encode(&buf, sheet, &jpeg.Options{Quality: quality}); err != nil {
			return nil, err
		}
		if buf.Len() <= 1_500_000 {
			return buf.Bytes(), nil
		}
	}
	return nil, fmt.Errorf("time-lapse exceeds public photo limit")
}
