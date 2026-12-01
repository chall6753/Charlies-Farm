package camera

import (
	"bytes"
	"context"
	"errors"
	"fmt"
	"image/jpeg"
	"io"
	"net/http"
	"net/url"
	"os"
	"os/exec"
	"path/filepath"
	"time"

	_ "time/tzdata"
)

type Capture struct {
	Source      string // Empty selects the original Reolink snapshot source.
	CameraURL   string
	FFmpegPath  string // Optional path to the local FFmpeg executable for Tapo.
	Username    string
	Password    string
	Directory   string
	TimeZone    string
	WindowStart string
	WindowEnd   string
}

const maxSnapshotSize = 16 << 20

func (c Capture) SaveDaily(ctx context.Context, now time.Time) (bool, error) {
	return c.capture(ctx, now, false)
}

// SaveNow is for manual verification. It shares the date and no-overwrite
// rules with scheduled captures and only bypasses the capture window.
func (c Capture) SaveNow(ctx context.Context, now time.Time) (bool, error) {
	return c.capture(ctx, now, true)
}

func (c Capture) capture(ctx context.Context, now time.Time, manual bool) (bool, error) {
	if c.Source == "tapo" {
		return c.save(ctx, now, manual, captureTapoFrame)
	}
	transport := http.DefaultTransport.(*http.Transport).Clone()
	transport.Proxy = nil
	defer transport.CloseIdleConnections()
	client := http.Client{
		Transport:     transport,
		Timeout:       15 * time.Second,
		CheckRedirect: func(*http.Request, []*http.Request) error { return http.ErrUseLastResponse },
	}
	return c.save(ctx, now, manual, c.reolinkSnapshot(&client, now))
}

type photoSource func(context.Context, *url.URL, string) ([]byte, error)

func (c Capture) endpoint() (*url.URL, error) {
	endpoint, err := url.Parse(c.CameraURL)
	if err != nil || endpoint.Hostname() == "" || endpoint.User != nil || endpoint.RawQuery != "" ||
		endpoint.ForceQuery || endpoint.Fragment != "" {
		return nil, errors.New("camera URL must specify a host without credentials, query, or fragment")
	}
	switch c.Source {
	case "", "reolink":
		if (endpoint.Scheme == "https" || endpoint.Scheme == "http") && (endpoint.Path == "" || endpoint.Path == "/") {
			return endpoint, nil
		}
		return nil, errors.New("Reolink camera URL must be an HTTP or HTTPS origin")
	case "tapo":
		if endpoint.Scheme == "rtsp" && (endpoint.Path == "/stream1" || endpoint.Path == "/stream2") {
			endpoint.User = url.UserPassword(c.Username, c.Password)
			return endpoint, nil
		}
		return nil, errors.New("Tapo camera URL must use RTSP with /stream1 or /stream2")
	default:
		return nil, errors.New("capture source must be reolink or tapo")
	}
}

func (c Capture) save(ctx context.Context, now time.Time, manual bool, source photoSource) (bool, error) {
	if c.Directory == "" || c.Username == "" || c.Password == "" || c.TimeZone == "" {
		return false, errors.New("directory, camera credentials and time zone are required")
	}
	location, err := time.LoadLocation(c.TimeZone)
	if err != nil {
		return false, fmt.Errorf("invalid time zone: %w", err)
	}
	start, startErr := time.Parse("15:04", c.WindowStart)
	end, endErr := time.Parse("15:04", c.WindowEnd)
	if startErr != nil || endErr != nil || !start.Before(end) {
		return false, errors.New("capture window must be within one calendar day, using HH:MM")
	}
	endpoint, err := c.endpoint()
	if err != nil {
		return false, err
	}
	local := now.In(location)
	clock := local.Format("15:04")
	if !manual && (clock < start.Format("15:04") || clock >= end.Format("15:04")) {
		return false, nil
	}
	output := filepath.Join(c.Directory, local.Format(DateFormat)+".jpg")
	if info, err := os.Lstat(output); err == nil {
		if !info.Mode().IsRegular() {
			return false, errors.New("daily photo path is occupied")
		}
		return false, nil
	} else if !os.IsNotExist(err) {
		return false, err
	}

	data, err := source(ctx, endpoint, c.FFmpegPath)
	if err != nil {
		return false, err
	}
	config, err := jpeg.DecodeConfig(bytes.NewReader(data))
	if err != nil || config.Width > 8192 || config.Height > 8192 {
		return false, errors.New("camera did not return a supported JPEG; check snapshot credentials")
	}
	if _, err := jpeg.Decode(bytes.NewReader(data)); err != nil {
		return false, errors.New("camera returned an incomplete or invalid JPEG")
	}
	if err := os.MkdirAll(c.Directory, 0700); err != nil {
		return false, err
	}
	file, err := os.CreateTemp(c.Directory, ".capture-*")
	if err != nil {
		return false, err
	}
	defer os.Remove(file.Name())
	_, writeErr := file.Write(data)
	closeErr := file.Close()
	if err := errors.Join(writeErr, closeErr); err != nil {
		return false, err
	}
	// Publish the complete image atomically, without replacing a concurrent capture.
	if err := os.Link(file.Name(), output); os.IsExist(err) {
		return false, nil
	} else if err != nil {
		return false, err
	}
	return true, nil
}

func (c Capture) reolinkSnapshot(client *http.Client, now time.Time) photoSource {
	return func(ctx context.Context, endpoint *url.URL, _ string) ([]byte, error) {
		endpoint.Path = "/cgi-bin/api.cgi"
		endpoint.RawQuery = url.Values{
			"cmd": {"Snap"}, "channel": {"0"}, "rs": {fmt.Sprint(now.UnixNano())},
			"user": {c.Username}, "password": {c.Password},
		}.Encode()
		request, err := http.NewRequestWithContext(ctx, http.MethodGet, endpoint.String(), nil)
		if err != nil {
			return nil, errors.New("could not create camera request")
		}
		response, err := client.Do(request)
		if err != nil {
			return nil, errors.New("camera snapshot request failed; check network, port and TLS settings")
		}
		defer response.Body.Close()
		if response.StatusCode != http.StatusOK {
			return nil, fmt.Errorf("camera snapshot returned HTTP %d", response.StatusCode)
		}
		data, err := io.ReadAll(io.LimitReader(response.Body, maxSnapshotSize+1))
		if err != nil || len(data) > maxSnapshotSize {
			return nil, errors.New("camera snapshot could not be read or exceeds 16 MiB")
		}
		return data, nil
	}
}

func captureTapoFrame(ctx context.Context, endpoint *url.URL, ffmpeg string) ([]byte, error) {
	if ffmpeg == "" {
		ffmpeg = "ffmpeg"
	}
	// FFmpeg captures one video frame. Its stderr can contain the RTSP URL,
	// so return only errors that omit subprocess arguments and diagnostics.
	ctx, cancel := context.WithTimeout(ctx, 20*time.Second)
	defer cancel()
	cmd := exec.CommandContext(ctx, ffmpeg, "-nostdin", "-loglevel", "error",
		"-rtsp_transport", "tcp", "-i", endpoint.String(), "-map", "0:v:0",
		"-frames:v", "1", "-c:v", "mjpeg", "-q:v", "2", "-f", "image2pipe", "pipe:1")
	output, err := cmd.StdoutPipe()
	if err != nil || cmd.Start() != nil {
		return nil, errors.New("could not start FFmpeg; check FFmpegPath")
	}
	data, readErr := io.ReadAll(io.LimitReader(output, maxSnapshotSize+1))
	if len(data) > maxSnapshotSize {
		cancel()
		_ = cmd.Wait()
		return nil, errors.New("Tapo snapshot exceeds 16 MiB")
	}
	waitErr := cmd.Wait()
	if ctx.Err() != nil {
		return nil, errors.New("Tapo snapshot timed out or was canceled")
	}
	if readErr != nil || waitErr != nil || len(data) == 0 {
		return nil, errors.New("FFmpeg could not capture a Tapo frame; check RTSP access and the Camera Account")
	}
	return data, nil
}
