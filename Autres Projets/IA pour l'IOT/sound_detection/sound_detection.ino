// ═══════════════════════════════════════════════════════════
//  Détection de sons impulsionnels - TinyML Arduino Nano 33 BLE Sense
//  Micro : MP34DT05-A @ 16kHz | Modèle : CNN int8 quantifié
// ═══════════════════════════════════════════════════════════

#include <Chirale_TensorFlowLite.h>
#include <tensorflow/lite/micro/all_ops_resolver.h>
#include <tensorflow/lite/micro/micro_interpreter.h>
#include <tensorflow/lite/schema/schema_generated.h>
#include <PDM.h>
#include <arm_math.h>
#include "sound_model.h"

// ─── Paramètres audio ───────────────────────────────────────
#define SAMPLE_RATE       16000
#define FRAME_SIZE        512
#define HOP_SIZE          256
#define N_MFCC            13
#define N_FRAMES          32
#define N_FILTERS         26
#define AUDIO_BUFFER_SIZE (HOP_SIZE * N_FRAMES + FRAME_SIZE)

// ─── Paramètres modèle ──────────────────────────────────────
#define N_OUTPUTS  3
#define ARENA_SIZE (30 * 1024)

// ─── Labels ─────────────────────────────────────────────────
const char* labels[] = {"clapping", "door_wood_knock", "wind"};

// ─── Buffers audio ──────────────────────────────────────────
short        pdm_buffer[256];
volatile int pdm_samples_ready = 0;
int16_t      audio_buffer[AUDIO_BUFFER_SIZE];
int          audio_write_pos = 0;

// ─── TFLite ─────────────────────────────────────────────────
uint8_t tensor_arena[ARENA_SIZE];
tflite::MicroInterpreter* interpreter = nullptr;
TfLiteTensor* input  = nullptr;
TfLiteTensor* output = nullptr;

// ─── FFT + tables précalculées ──────────────────────────────
static arm_rfft_fast_instance_f32 fft_instance;
static float hamming_table[FRAME_SIZE];
static int   mel_bin[N_FILTERS + 2];

void precompute_hamming() {
  for (int n = 0; n < FRAME_SIZE; n++)
    hamming_table[n] = 0.54f - 0.46f * cosf(2.0f * M_PI * n / (FRAME_SIZE - 1));
}

void precompute_mel_bins() {
  auto hz2mel = [](float hz) { return 2595.0f * log10f(1.0f + hz / 700.0f); };
  auto mel2hz = [](float mel) { return 700.0f * (powf(10.0f, mel / 2595.0f) - 1.0f); };
  float mel_low  = hz2mel(0.0f);
  float mel_high = hz2mel(SAMPLE_RATE / 2.0f);
  for (int i = 0; i < N_FILTERS + 2; i++) {
    float mel  = mel_low + i * (mel_high - mel_low) / (N_FILTERS + 1);
    float hz   = mel2hz(mel);
    mel_bin[i] = (int)floorf((FRAME_SIZE + 1) * hz / SAMPLE_RATE);
  }
}

// ─── Callback PDM ───────────────────────────────────────────
void onPDMdata() {
  int bytes = PDM.available();
  PDM.read(pdm_buffer, bytes);
  pdm_samples_ready = bytes / 2;
}

// ─── Calcul MFCC - écriture int8 quantifiée dans input ─────
void compute_mfcc(int16_t* audio) {
  static float fft_input[FRAME_SIZE];
  static float fft_output[FRAME_SIZE];

  // Paramètres de quantification de l'input (issus du modèle int8)
  const float   in_scale      = input->params.scale;
  const int32_t in_zero_point = input->params.zero_point;

  for (int frame = 0; frame < N_FRAMES; frame++) {
    int start = frame * HOP_SIZE;

    // 1. Fenêtre de Hamming
    for (int n = 0; n < FRAME_SIZE; n++)
      fft_input[n] = audio[start + n] * hamming_table[n] / 32768.0f;

    // 2. FFT CMSIS-DSP O(N log N)
    arm_rfft_fast_f32(&fft_instance, fft_input, fft_output, 0);

    // 3. Spectre de puissance
    float spectrum[FRAME_SIZE / 2 + 1];
    spectrum[0]            = fft_output[0] * fft_output[0];
    spectrum[FRAME_SIZE/2] = fft_output[1] * fft_output[1];
    for (int k = 1; k < FRAME_SIZE / 2; k++)
      spectrum[k] = fft_output[2*k]*fft_output[2*k]
                  + fft_output[2*k+1]*fft_output[2*k+1];

    // 4. Mel filterbank
    float filter_energies[N_FILTERS];
    memset(filter_energies, 0, sizeof(filter_energies));
    for (int m = 1; m <= N_FILTERS; m++) {
      int lo = mel_bin[m-1], mid = mel_bin[m], hi = mel_bin[m+1];
      for (int k = lo;  k < mid; k++)
        filter_energies[m-1] += spectrum[k] * (float)(k - lo)  / (mid - lo);
      for (int k = mid; k < hi;  k++)
        filter_energies[m-1] += spectrum[k] * (float)(hi - k)  / (hi - mid);
      filter_energies[m-1] = logf(filter_energies[m-1] + 1e-10f);
    }

    // 5. DCT - MFCC float - quantifié en int8
    for (int c = 0; c < N_MFCC; c++) {
      float val = 0;
      for (int m = 0; m < N_FILTERS; m++)
        val += filter_energies[m] * cosf(M_PI * c * (m + 0.5f) / N_FILTERS);

      float val_norm = val / 10.0f;  // normalisation identique au notebook

      // Quantification float - int8 : q = round(val / scale) + zero_point
      int32_t q = (int32_t)roundf(val_norm / in_scale) + in_zero_point;
      q = constrain(q, -128, 127);
      input->data.int8[c * N_FRAMES + frame] = (int8_t)q;
    }
  }
}

// ─── Setup ──────────────────────────────────────────────────
void setup() {
  Serial.begin(115200);
  while (!Serial);
  pinMode(LED_BUILTIN, OUTPUT);

  arm_rfft_fast_init_f32(&fft_instance, FRAME_SIZE);
  precompute_hamming();
  precompute_mel_bins();
  Serial.println(" FFT + Hamming + Mel bins OK");

  PDM.onReceive(onPDMdata);
  PDM.setGain(30);
  if (!PDM.begin(1, SAMPLE_RATE)) {
    Serial.println(" PDM init failed!"); while (1);
  }
  Serial.println(" Micro PDM @ 16kHz OK");

  const tflite::Model* model = tflite::GetModel(sound_model);
  if (model->version() != TFLITE_SCHEMA_VERSION) {
    Serial.println(" Modèle incompatible !"); while (1);
  }

  static tflite::AllOpsResolver resolver;
  static tflite::MicroInterpreter static_interpreter(
      model, resolver, tensor_arena, ARENA_SIZE);
  interpreter = &static_interpreter;

  if (interpreter->AllocateTensors() != kTfLiteOk) {
    Serial.println(" AllocateTensors failed!"); while (1);
  }

  input  = interpreter->input(0);
  output = interpreter->output(0);

  // Afficher les paramètres de quantification pour debug
  Serial.print(" Input  type="); Serial.print(input->type);
  Serial.print(" scale=");         Serial.print(input->params.scale, 6);
  Serial.print(" zero_point=");    Serial.println(input->params.zero_point);
  Serial.print(" Output type="); Serial.print(output->type);
  Serial.print(" scale=");         Serial.print(output->params.scale, 6);
  Serial.print(" zero_point=");    Serial.println(output->params.zero_point);

  Serial.println(" Modèle TFLite chargé !");
  Serial.println("  En écoute...");
}

// ─── Loop ───────────────────────────────────────────────────
void loop() {
  if (pdm_samples_ready > 0) {
    int n = pdm_samples_ready;
    pdm_samples_ready = 0;
    for (int i = 0; i < n && audio_write_pos < AUDIO_BUFFER_SIZE; i++)
      audio_buffer[audio_write_pos++] = pdm_buffer[i];
  }

  if (audio_write_pos >= AUDIO_BUFFER_SIZE) {
    audio_write_pos = 0;

    compute_mfcc(audio_buffer);

    if (interpreter->Invoke() != kTfLiteOk) {
      Serial.println(" Invoke failed!"); return;
    }

    // Dequantification int8 - float
    // formule : float = (int8 - zero_point) * scale
    const float   out_scale      = output->params.scale;
    const int32_t out_zero_point = output->params.zero_point;

    float scores[N_OUTPUTS];
    for (int i = 0; i < N_OUTPUTS; i++)
      scores[i] = (output->data.int8[i] - out_zero_point) * out_scale;

    int best = 0;
    for (int i = 1; i < N_OUTPUTS; i++)
      if (scores[i] > scores[best]) best = i;

    Serial.print("Détecté : ");
    Serial.print(labels[best]);
    Serial.print("  (clap=");  Serial.print(scores[0], 3);
    Serial.print(" knock=");   Serial.print(scores[1], 3);
    Serial.print(" wind=");    Serial.print(scores[2], 3);
    Serial.println(")");

    if (best == 0 || best == 1) {
      digitalWrite(LED_BUILTIN, HIGH);
      delay(300);
      digitalWrite(LED_BUILTIN, LOW);
    }
  }
}
