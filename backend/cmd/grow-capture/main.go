package main

import (
	"charlies-farm/simulator/internal/camera"
	"context"
	"encoding/json"
	"flag"
	"io"
	"log"
	"os"
	"time"
)

func main() {
	path := flag.String("config", "", "Path to the private capture JSON configuration, or - for stdin")
	manual := flag.Bool("now", false, "Capture outside the configured window without replacing today's photo")
	flag.Parse()
	if *path == "" {
		log.Fatal("provide -config with the private capture configuration path")
	}
	var input io.Reader = os.Stdin
	if *path != "-" {
		file, err := os.Open(*path)
		if err != nil {
			log.Fatal(err)
		}
		defer file.Close()
		input = file
	}
	var config camera.Capture
	decoder := json.NewDecoder(input)
	decoder.DisallowUnknownFields()
	if err := decoder.Decode(&config); err != nil {
		log.Fatal("invalid capture configuration")
	}
	save := config.SaveDaily
	if *manual {
		save = config.SaveNow
	}
	if saved, err := save(context.Background(), time.Now()); err != nil {
		log.Fatal(err)
	} else if saved {
		log.Print("Saved today's grow photo.")
	} else if *manual {
		log.Print("Today's grow photo already exists.")
	}
}
