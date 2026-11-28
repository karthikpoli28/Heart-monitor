// Supabase Edge Function: "explain"
// Reads the last 10 minutes of heart rate readings and asks an AI model
// to explain them in plain language. The AI key stays here on the server,
// so it is never visible in the phone app.

// These headers let a web page on another address call this function
const CORS = {
  "Access-Control-Allow-Origin": "*",
  "Access-Control-Allow-Headers": "apikey, content-type, authorization, x-client-info",
  "Access-Control-Allow-Methods": "POST, OPTIONS",
};

// Which AI model to use. If Groq retires this one, pick another
// from the model list in the Groq console and change this line.
const AI_MODEL = "openai/gpt-oss-120b";

// Instructions that shape how the AI answers
const SYSTEM = `You explain heart rate readings from a prototype sensor to a general user.
Write at most 4 short sentences in plain language, with no headings or lists.
Say how the level compares with the typical adult resting range of 60 to 100 BPM,
and describe the trend over the period (steady, rising, falling, or variable).
Mention once that a prototype sensor can be thrown off by movement or a loose strap.
Do not diagnose, do not give medical advice, and do not speculate about illnesses.`;

function json(body: unknown, status = 200) {
  return new Response(JSON.stringify(body), {
    status,
    headers: { ...CORS, "Content-Type": "application/json" },
  });
}

Deno.serve(async (req) => {
  // Browsers send an OPTIONS request first to ask permission
  if (req.method === "OPTIONS") return new Response("ok", { headers: CORS });

  try {
    // 1. Read the last 10 minutes of readings from the database.
    //    We reuse the publishable key the app sent with its request.
    const apikey = req.headers.get("apikey") ?? "";
    const since = new Date(Date.now() - 10 * 60 * 1000).toISOString();
    const dataUrl = `${Deno.env.get("SUPABASE_URL")}/rest/v1/readings` +
      `?select=bpm,created_at&created_at=gte.${encodeURIComponent(since)}` +
      `&order=created_at.asc&limit=150`;
    const dataReply = await fetch(dataUrl, { headers: { apikey } });
    if (!dataReply.ok) return json({ error: "Could not read the readings (" + dataReply.status + ")" }, 500);
    const rows: { bpm: number; created_at: string }[] = await dataReply.json();

    if (rows.length < 3) {
      return json({ explanation: "There are not enough recent readings to explain yet. Keep the sensor on for a minute and try again." });
    }

    // 2. Summarise the readings into a few numbers
    const values = rows.map((r) => r.bpm);
    const lowest = Math.min(...values);
    const highest = Math.max(...values);
    const average = Math.round(values.reduce((a, b) => a + b, 0) / values.length);
    const minutes = Math.max(1, Math.round(
      (new Date(rows[rows.length - 1].created_at).getTime() - new Date(rows[0].created_at).getTime()) / 60000,
    ));

    // Keep about 20 evenly spaced values so the AI can see the shape
    const step = Math.max(1, Math.floor(values.length / 20));
    const series = values.filter((_, i) => i % step === 0).join(", ");

    const question =
      `Heart rate readings over about ${minutes} minute(s), ${values.length} readings.\n` +
      `Latest: ${values[values.length - 1]} BPM. Average: ${average}. Lowest: ${lowest}. Highest: ${highest}.\n` +
      `Values in time order: ${series}.\n` +
      `Explain this to the user.`;

    // 3. Ask the AI model (Groq's free tier)
    const aiReply = await fetch("https://api.groq.com/openai/v1/chat/completions", {
      method: "POST",
      headers: {
        "Authorization": "Bearer " + (Deno.env.get("GROQ_API_KEY") ?? ""),
        "Content-Type": "application/json",
      },
      body: JSON.stringify({
        model: AI_MODEL,
        max_tokens: 1000,
        messages: [
          { role: "system", content: SYSTEM },
          { role: "user", content: question },
        ],
      }),
    });
    const ai = await aiReply.json();
    if (!aiReply.ok) return json({ error: ai?.error?.message ?? "The AI service returned an error" }, 502);

    // 4. Pick the text out of the AI's answer and send it back to the app
    const text = (ai.choices?.[0]?.message?.content ?? "").trim();

    return json({ explanation: text || "The AI did not return an explanation. Please try again." });
  } catch (err) {
    return json({ error: String(err) }, 500);
  }
});
