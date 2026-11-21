package main

import (
	"charlies-farm/simulator/internal/camera"
	"context"
	"encoding/json"
	"flag"
	"log"
	"os"
	"time"
)

func main() {
	path := flag.String("config", "", "Path to the private capture JSON configuration")
	flag.Parse()
	if *path == "" {
		log.Fatal("provide -config with the private capture configuration path")
	}
	file, err := os.Open(*path)
	if err != nil {
		log.Fatal(err)
	}
	defer file.Close()
	var config camera.Capture
	decoder := json.NewDecoder(file)
	decoder.DisallowUnknownFields()
	if err := decoder.Decode(&config); err != nil {
		log.Fatal("invalid capture configuration")
	}
	if saved, err := config.SaveDaily(context.Background(), time.Now()); err != nil {
		log.Fatal(err)
	} else if saved {
		log.Print("Saved today's grow photo.")
	}
}
